"""Core FastAPI application for the DJ 101 VocalCloner RVC v2 server.

Separated from Modal decorators so routes, auth, path-traversal protection,
and upload/convert/train contracts can be tested locally with FastAPI TestClient.
"""

from __future__ import annotations

import hmac
import io
import json
import os
import re
import shutil
import time
import uuid
import zipfile
from pathlib import Path
from typing import Callable, Optional

from fastapi import Depends, FastAPI, File, Form, Header, HTTPException, Response, UploadFile

VOICE_ID_RE = re.compile(r"^[a-zA-Z0-9][a-zA-Z0-9_-]{0,47}$")
ALLOWED_AUDIO_EXTS = {".wav", ".mp3", ".flac", ".ogg", ".m4a", ".aif", ".aiff"}


def sanitize_voice_id(raw_name: str) -> str:
    """Converts a human-friendly voice name into a safe directory slug."""
    cleaned = re.sub(r"[^a-zA-Z0-9_-]+", "_", (raw_name or "").strip()).strip("_")
    if not cleaned:
        cleaned = f"voice_{uuid.uuid4().hex[:8]}"
    cleaned = cleaned[:48]
    if not VOICE_ID_RE.match(cleaned):
        raise HTTPException(status_code=400, detail="Invalid voice name/ID.")
    return cleaned


def validate_existing_voice_id(voice_id: str) -> str:
    if not voice_id or not VOICE_ID_RE.match(voice_id):
        raise HTTPException(status_code=400, detail="Invalid voice_id format.")
    return voice_id


def verify_bearer_token(
    authorization: Optional[str] = Header(default=None),
) -> None:
    expected = os.environ.get("DJ101_API_TOKEN", "").strip()
    if not expected:
        # If operator intentionally did not set DJ101_API_TOKEN, allow access (dev mode)
        return
    if not authorization or not authorization.startswith("Bearer "):
        raise HTTPException(status_code=401, detail="Missing Bearer token.")
    provided = authorization[len("Bearer ") :].strip()
    if not hmac.compare_digest(provided, expected):
        raise HTTPException(status_code=403, detail="Invalid API token.")


def _safe_extract_rvc_zip(zip_bytes: bytes, dest_dir: Path) -> tuple[bool, bool]:
    """Safely extracts the first .pth and optional .index from an uploaded zip archive."""
    found_pth = False
    found_index = False
    with zipfile.ZipFile(io.BytesIO(zip_bytes)) as zf:
        for member in zf.infolist():
            if member.is_dir():
                continue
            name_lower = Path(member.filename).name.lower()
            if not name_lower or name_lower.startswith("."):
                continue
            # Ignore training generator/discriminator checkpoints if an inference export exists
            if name_lower.endswith(".pth") and not name_lower.startswith(("g_", "d_")):
                if not found_pth:
                    (dest_dir / "model.pth").write_bytes(zf.read(member))
                    found_pth = True
            elif name_lower.endswith(".index"):
                if not found_index:
                    (dest_dir / "model.index").write_bytes(zf.read(member))
                    found_index = True
    return found_pth, found_index


def create_rvc_api(
    storage_root: Path,
    run_convert_fn: Callable[..., bytes],
    spawn_train_fn: Callable[..., None],
    commit_volume_fn: Optional[Callable[[], None]] = None,
    reload_volume_fn: Optional[Callable[[], None]] = None,
) -> FastAPI:
    app = FastAPI(title="DJ 101 VocalCloner RVC v2 Server", version="1.0.0")

    voices_dir = storage_root / "voices"
    datasets_dir = storage_root / "datasets"
    jobs_dir = storage_root / "jobs"
    for d in (voices_dir, datasets_dir, jobs_dir):
        d.mkdir(parents=True, exist_ok=True)

    def _reload() -> None:
        if reload_volume_fn is not None:
            reload_volume_fn()

    def _commit() -> None:
        if commit_volume_fn is not None:
            commit_volume_fn()

    @app.get("/health")
    def health():
        return {"status": "ok", "engine": "rvc-v2-applio-3.8.1"}

    @app.get("/voices", dependencies=[Depends(verify_bearer_token)])
    def list_voices():
        _reload()
        voices = []
        if voices_dir.exists():
            for entry in sorted(voices_dir.iterdir()):
                if not entry.is_dir():
                    continue
                pth_file = entry / "model.pth"
                if not pth_file.exists():
                    continue
                meta_path = entry / "meta.json"
                meta = {}
                if meta_path.exists():
                    try:
                        meta = json.loads(meta_path.read_text(encoding="utf-8"))
                    except Exception:
                        meta = {}
                voices.append(
                    {
                        "id": entry.name,
                        "name": meta.get("name", entry.name),
                        "has_index": (entry / "model.index").exists(),
                        "epochs": meta.get("epochs"),
                        "sample_rate": meta.get("sample_rate", 40000),
                        "created_at": meta.get("created_at"),
                    }
                )
        return {"voices": voices}

    @app.post("/convert", dependencies=[Depends(verify_bearer_token)])
    async def convert_vocal(
        audio: UploadFile = File(...),
        voice_id: str = Form(...),
        pitch_shift: int = Form(0),
        strength: float = Form(0.5),
        remove_background_noise: str = Form("false"),
        protect: float = Form(0.35),
        volume_envelope: float = Form(0.25),
    ):
        _reload()
        safe_id = validate_existing_voice_id(voice_id.strip())
        voice_dir = voices_dir / safe_id
        if not (voice_dir / "model.pth").exists():
            raise HTTPException(
                status_code=404,
                detail=f"Voice '{safe_id}' not found. Upload a .pth model or train a voice first.",
            )

        audio_bytes = await audio.read()
        if not audio_bytes:
            raise HTTPException(status_code=400, detail="Uploaded audio file is empty.")

        clamped_pitch = max(-24, min(24, int(pitch_shift)))
        clamped_index_rate = max(0.0, min(1.0, float(strength)))
        clamped_protect = max(0.0, min(0.5, float(protect)))
        clamped_rms = max(0.0, min(1.0, float(volume_envelope)))
        cleanup = str(remove_background_noise).strip().lower() in ("true", "1", "yes")

        try:
            out_wav = run_convert_fn(
                audio_bytes=audio_bytes,
                voice_id=safe_id,
                pitch_shift=clamped_pitch,
                index_rate=clamped_index_rate,
                protect=clamped_protect,
                volume_envelope=clamped_rms,
                remove_noise=cleanup,
            )
        except Exception as exc:
            raise HTTPException(status_code=500, detail=f"RVC conversion failed: {exc}") from exc

        return Response(content=out_wav, media_type="audio/wav")

    @app.post("/voices/upload", dependencies=[Depends(verify_bearer_token)])
    async def upload_or_train_voice(
        file: UploadFile = File(...),
        voice_name: str = Form(""),
        index_file: Optional[UploadFile] = File(default=None),
        epochs: int = Form(200),
        sample_rate: int = Form(40000),
    ):
        """
        Dual-mode endpoint called by DJ 101 VocalCloner's 'Upload / Train Voice' button:
        - Upload a pre-trained `.pth` (with optional `.index`) or `.zip` -> installs immediately.
        - Upload a dry singing `.wav`/`.mp3`/`.flac` dataset -> starts async RVC v2 GPU training.
        """
        _reload()
        raw_filename = Path(file.filename or "voice_upload").name
        ext = Path(raw_filename).suffix.lower()
        stem = Path(raw_filename).stem
        display_name = voice_name.strip() or stem
        voice_id = sanitize_voice_id(display_name)
        payload = await file.read()

        if not payload:
            raise HTTPException(status_code=400, detail="Uploaded file is empty.")

        # Mode A: Instant install of pre-trained RVC v2 model (.pth or .zip)
        if ext in (".pth", ".zip"):
            dest_dir = voices_dir / voice_id
            dest_dir.mkdir(parents=True, exist_ok=True)
            has_index = False

            if ext == ".pth":
                (dest_dir / "model.pth").write_bytes(payload)
                if index_file is not None:
                    idx_bytes = await index_file.read()
                    if idx_bytes:
                        (dest_dir / "model.index").write_bytes(idx_bytes)
                        has_index = True
            else:
                try:
                    found_pth, has_index = _safe_extract_rvc_zip(payload, dest_dir)
                except zipfile.BadZipFile as exc:
                    raise HTTPException(status_code=400, detail="Invalid ZIP archive.") from exc
                if not found_pth:
                    shutil.rmtree(dest_dir, ignore_errors=True)
                    raise HTTPException(
                        status_code=400,
                        detail="ZIP archive did not contain an RVC inference .pth model.",
                    )

            meta = {
                "id": voice_id,
                "name": display_name,
                "has_index": has_index,
                "sample_rate": sample_rate,
                "created_at": int(time.time()),
                "source": "uploaded_model",
            }
            (dest_dir / "meta.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
            _commit()

            return {
                "status": "ready",
                "voice_id": voice_id,
                "name": display_name,
                "has_index": has_index,
                "message": f"Installed RVC v2 model '{display_name}' ({voice_id}). Ready to clone!",
            }

        # Mode B: Upload dry vocal audio (.wav / .mp3 / .flac) -> async GPU training job
        if ext in ALLOWED_AUDIO_EXTS:
            ds_dir = datasets_dir / voice_id
            ds_dir.mkdir(parents=True, exist_ok=True)
            ds_file = ds_dir / f"dataset_{int(time.time())}{ext}"
            ds_file.write_bytes(payload)

            clamped_epochs = max(20, min(600, int(epochs)))
            sr = 48000 if int(sample_rate) >= 44100 else 40000
            job_id = f"train_{voice_id}_{uuid.uuid4().hex[:8]}"

            job_doc = {
                "job_id": job_id,
                "voice_id": voice_id,
                "name": display_name,
                "status": "queued",
                "stage": "Queued for A10 GPU training...",
                "epochs": clamped_epochs,
                "sample_rate": sr,
                "created_at": int(time.time()),
                "error": None,
            }
            (jobs_dir / f"{job_id}.json").write_text(json.dumps(job_doc, indent=2), encoding="utf-8")
            _commit()

            spawn_train_fn(
                job_id=job_id,
                voice_id=voice_id,
                display_name=display_name,
                epochs=clamped_epochs,
                sample_rate=sr,
            )

            return {
                "status": "training",
                "job_id": job_id,
                "voice_id": voice_id,
                "name": display_name,
                "message": f"Training '{display_name}' ({clamped_epochs} epochs) on Modal GPU...",
            }

        raise HTTPException(
            status_code=400,
            detail=f"Unsupported file type '{ext}'. Upload a .pth/.zip RVC model or a dry .wav/.mp3/.flac vocal dataset.",
        )

    @app.get("/train/{job_id}", dependencies=[Depends(verify_bearer_token)])
    def get_training_status(job_id: str):
        _reload()
        if not VOICE_ID_RE.match(job_id):
            raise HTTPException(status_code=400, detail="Invalid job_id.")
        job_path = jobs_dir / f"{job_id}.json"
        if not job_path.exists():
            raise HTTPException(status_code=404, detail="Training job not found.")
        return json.loads(job_path.read_text(encoding="utf-8"))

    @app.delete("/voices/{voice_id}", dependencies=[Depends(verify_bearer_token)])
    def delete_voice(voice_id: str):
        _reload()
        safe_id = validate_existing_voice_id(voice_id)
        voice_dir = voices_dir / safe_id
        if not voice_dir.exists():
            raise HTTPException(status_code=404, detail="Voice not found.")
        shutil.rmtree(voice_dir, ignore_errors=True)
        _commit()
        return {"status": "deleted", "voice_id": safe_id}

    return app
