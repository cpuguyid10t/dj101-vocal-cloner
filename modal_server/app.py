"""DJ 101 VocalCloner — Serverless GPU Backend for 101 Model (RVC v2 / Applio 3.8.1).

Deploy in one command:
    modal deploy modal_server/app.py

Features:
- Multi-user Email + Password accounts with Invite Codes & per-user quotas (stored on Volume)
- Per-user private voices + shared DJ 101 house voices
- CPU FastAPI gateway (cheap, instant auth & /voices without waking GPUs)
- L4 GPU RVC v2 inference (RMVPE pitch extraction + ContentVec + FAISS index)
- A10 GPU async RVC v2 voice training (preprocess -> extract -> train -> index -> export)
"""

from __future__ import annotations

import glob
import json
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

import modal

APP_NAME = "dj101-vocal-cloner-rvc"
APPLIO_TAG = "3.8.1"
VOLUME_PATH = "/vol"
APPLIO_DIR = "/opt/applio"

app = modal.App(APP_NAME)
models_vol = modal.Volume.from_name("dj101-rvc-voices", create_if_missing=True)

# Master admin token secret (used by admin.py to create invite codes & manage beta testers):
#   modal secret create dj101-auth DJ101_API_TOKEN="your-admin-secret-token"
auth_secret = modal.Secret.from_name("dj101-auth")

# Lightweight CPU image for the FastAPI gateway
web_image = (
    modal.Image.debian_slim(python_version="3.11")
    .pip_install("fastapi>=0.115.0", "python-multipart>=0.0.12")
    .add_local_file(Path(__file__).parent / "api_core.py", remote_path="/root/api_core.py")
)

# Full CUDA GPU image with Applio 3.8.1 headless engine + pretrained RMVPE/ContentVec/HiFi-GAN weights baked in
rvc_image = (
    modal.Image.debian_slim(python_version="3.11")
    .apt_install("git", "ffmpeg", "libsndfile1", "libportaudio2")
    .run_commands(
        f"git clone --depth 1 --branch {APPLIO_TAG} https://github.com/IAHispano/Applio.git {APPLIO_DIR}",
        f"pip install --no-cache-dir -r {APPLIO_DIR}/requirements-engine.txt python-multipart",
        # Pre-download RVC v2 base weights (RMVPE, ContentVec, HiFi-GAN G/D pretraineds) into the image layer
        f"cd {APPLIO_DIR} && python -c \"import core; core.run_prerequisites_script(pretraineds_hifigan=True, models=True, exe=False)\"",
    )
    .add_local_file(Path(__file__).parent / "api_core.py", remote_path="/root/api_core.py")
)


def _update_job(job_id: str, **fields) -> None:
    jobs_dir = Path(VOLUME_PATH) / "jobs"
    jobs_dir.mkdir(parents=True, exist_ok=True)
    job_path = jobs_dir / f"{job_id}.json"
    doc = {}
    if job_path.exists():
        try:
            doc = json.loads(job_path.read_text(encoding="utf-8"))
        except Exception:
            doc = {}
    doc.update(fields)
    doc["updated_at"] = int(time.time())
    job_path.write_text(json.dumps(doc, indent=2), encoding="utf-8")
    models_vol.commit()


@app.cls(
    gpu="L4",
    image=rvc_image,
    volumes={VOLUME_PATH: models_vol},
    scaledown_window=90,
    timeout=300,
)
class RvcInference:
    @modal.enter()
    def setup(self):
        os.chdir(APPLIO_DIR)
        if APPLIO_DIR not in sys.path:
            sys.path.insert(0, APPLIO_DIR)
        import core  # noqa: PLC0415

        self.core = core

    @modal.method()
    def convert_audio(
        self,
        audio_bytes: bytes,
        voice_id: str,
        voice_rel_dir: str = "",
        pitch_shift: int = 0,
        index_rate: float = 0.5,
        protect: float = 0.35,
        volume_envelope: float = 0.25,
        remove_noise: bool = False,
    ) -> bytes:
        models_vol.reload()
        voice_dir = (Path(VOLUME_PATH) / voice_rel_dir) if voice_rel_dir else (Path(VOLUME_PATH) / "voices" / voice_id)
        pth_path = voice_dir / "model.pth"
        index_path = voice_dir / "model.index"

        if not pth_path.exists():
            raise FileNotFoundError(f"Missing voice model weights for '{voice_id}'.")

        with tempfile.TemporaryDirectory(prefix="dj101_infer_") as tmp:
            in_wav = Path(tmp) / "input.wav"
            out_wav = Path(tmp) / "output.wav"
            in_wav.write_bytes(audio_bytes)

            self.core.run_infer_script(
                pitch=int(pitch_shift),
                index_rate=float(index_rate) if index_path.exists() else 0.0,
                volume_envelope=float(volume_envelope),
                protect=float(protect),
                f0_method="rmvpe",
                input_path=str(in_wav),
                output_path=str(out_wav),
                pth_path=str(pth_path),
                index_path=str(index_path) if index_path.exists() else "",
                f0_autotune=False,
                f0_autotune_strength=1.0,
                proposed_pitch=False,
                proposed_pitch_threshold=155.0,
                export_format="WAV",
                embedder_model="contentvec",
                cleanup_mode="spectral" if remove_noise else "off",
            )

            if not out_wav.exists():
                raise RuntimeError("101 Model inference did not produce an output WAV file.")
            return out_wav.read_bytes()


@app.function(
    gpu="A10",
    image=rvc_image,
    volumes={VOLUME_PATH: models_vol},
    timeout=3600,
)
def train_rvc_voice_job(
    job_id: str,
    voice_id: str,
    display_name: str,
    model_slug: str = "",
    voice_rel_dir: str = "",
    dataset_rel_dir: str = "",
    owner_id: str = "admin",
    epochs: int = 200,
    sample_rate: int = 40000,
) -> None:
    os.chdir(APPLIO_DIR)
    if APPLIO_DIR not in sys.path:
        sys.path.insert(0, APPLIO_DIR)
    import core  # noqa: PLC0415

    models_vol.reload()
    dataset_path = (Path(VOLUME_PATH) / dataset_rel_dir) if dataset_rel_dir else (Path(VOLUME_PATH) / "datasets" / voice_id)
    voice_dir = (Path(VOLUME_PATH) / voice_rel_dir) if voice_rel_dir else (Path(VOLUME_PATH) / "voices" / voice_id)
    applio_model_name = model_slug or voice_id

    if not dataset_path.exists():
        _update_job(job_id, status="failed", stage="Dataset missing", error="Uploaded dataset directory not found.")
        return

    cpu_cores = max(2, min(8, os.cpu_count() or 4))

    try:
        _update_job(job_id, status="running", stage="1/4 Preprocessing dry vocal dataset...")
        res_pre = core.run_preprocess_script(
            model_name=applio_model_name,
            dataset_path=str(dataset_path),
            sample_rate=int(sample_rate),
            cpu_cores=cpu_cores,
            cut_preprocess="Automatic",
            process_effects=False,
            chunk_len=3.0,
            overlap_len=0.3,
            normalization_mode="post",
        )
        if "failed" in str(res_pre).lower():
            raise RuntimeError(str(res_pre))

        _update_job(job_id, status="running", stage="2/4 Extracting RMVPE pitch & vocal features...")
        res_ext = core.run_extract_script(
            model_name=applio_model_name,
            f0_method="rmvpe",
            cpu_cores=cpu_cores,
            gpu=0,
            sample_rate=int(sample_rate),
            embedder_model="contentvec",
            include_mutes=2,
        )
        if "failed" in str(res_ext).lower():
            raise RuntimeError(str(res_ext))

        _update_job(job_id, status="running", stage=f"3/4 Training 101 Model ({epochs} epochs)...")
        save_every = max(20, min(50, int(epochs) // 4))
        core.run_train_script(
            model_name=applio_model_name,
            save_every_epoch=save_every,
            save_only_latest=True,
            save_every_weights=True,
            total_epoch=int(epochs),
            sample_rate=int(sample_rate),
            batch_size=8,
            gpu=0,
            pretrained=True,
            cleanup=False,
            index_algorithm="Auto",
            cache_data_in_gpu=True,
            vocoder="HiFi-GAN",
            architecture="RVC",
        )

        _update_job(job_id, status="running", stage="4/4 Building voice retrieval index & finalizing...")
        core.run_index_script(applio_model_name, "Auto")

        log_dir = Path(APPLIO_DIR) / "logs" / applio_model_name
        pth_candidates = sorted(
            [
                p
                for p in glob.glob(str(log_dir / "*.pth"))
                if not Path(p).name.startswith(("G_", "D_"))
            ],
            key=os.path.getmtime,
            reverse=True,
        )
        if not pth_candidates:
            raise RuntimeError(f"Training completed but no exported voice model was found in {log_dir}.")

        index_candidates = sorted(glob.glob(str(log_dir / "*.index")), key=os.path.getmtime, reverse=True)

        voice_dir.mkdir(parents=True, exist_ok=True)
        shutil.copy2(pth_candidates[0], voice_dir / "model.pth")

        has_index = False
        if index_candidates:
            shutil.copy2(index_candidates[0], voice_dir / "model.index")
            has_index = True

        meta = {
            "id": voice_id,
            "name": display_name,
            "owner_id": owner_id,
            "has_index": has_index,
            "epochs": int(epochs),
            "sample_rate": int(sample_rate),
            "created_at": int(time.time()),
            "source": "dj101_trained_v2",
        }
        (voice_dir / "meta.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
        models_vol.commit()

        _update_job(
            job_id,
            status="ready",
            stage="Complete! Voice is ready to clone.",
            has_index=has_index,
            error=None,
        )
    except Exception as exc:
        _update_job(job_id, status="failed", stage="Training failed", error=str(exc))
        raise


@app.function(
    image=web_image,
    volumes={VOLUME_PATH: models_vol},
    secrets=[auth_secret],
    scaledown_window=120,
)
@modal.asgi_app()
def fastapi_app():
    from api_core import create_rvc_api  # noqa: PLC0415

    inference = RvcInference()

    def _run_convert(**kwargs) -> bytes:
        return inference.convert_audio.remote(**kwargs)

    def _spawn_train(**kwargs) -> None:
        train_rvc_voice_job.spawn(**kwargs)

    return create_rvc_api(
        storage_root=Path(VOLUME_PATH),
        run_convert_fn=_run_convert,
        spawn_train_fn=_spawn_train,
        commit_volume_fn=models_vol.commit,
        reload_volume_fn=models_vol.reload,
    )
