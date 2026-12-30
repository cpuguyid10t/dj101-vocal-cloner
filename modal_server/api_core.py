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
from typing import Callable, List, Optional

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


def _inspect_and_extract_zip(
    zip_bytes: bytes, voice_dest_dir: Path, dataset_dest_dir: Path
) -> tuple[str, bool, int]:
    """
    Safely inspects and extracts a ZIP archive:
    - If it contains an inference .pth (and optional .index), installs it into voice_dest_dir -> ("model", has_index, 1)
    - Otherwise if it contains audio stems (.wav/.mp3/.flac...), extracts them into dataset_dest_dir -> ("dataset", False, count)
    """
    with zipfile.ZipFile(io.BytesIO(zip_bytes)) as zf:
        members = [m for m in zf.infolist() if not m.is_dir()]
        pth_member = None
        index_member = None
        audio_members = []

        for m in members:
            base = Path(m.filename).name
            if not base or base.startswith(".") or "__MACOSX" in m.filename:
                continue
            low = base.lower()
            ext = Path(low).suffix
            if low.endswith(".pth") and not low.startswith(("g_", "d_")):
                if pth_member is None:
                    pth_member = m
            elif low.endswith(".index"):
                if index_member is None:
                    index_member = m
            elif ext in ALLOWED_AUDIO_EXTS:
                audio_members.append(m)

        if pth_member is not None:
            voice_dest_dir.mkdir(parents=True, exist_ok=True)
            (voice_dest_dir / "model.pth").write_bytes(zf.read(pth_member))
            has_index = False
            if index_member is not None:
                (voice_dest_dir / "model.index").write_bytes(zf.read(index_member))
                has_index = True
            return "model", has_index, 1

        if audio_members:
            dataset_dest_dir.mkdir(parents=True, exist_ok=True)
            stamp = int(time.time())
            for idx, m in enumerate(audio_members, start=1):
                ext = Path(m.filename).suffix.lower()
                safe_stem = re.sub(r"[^a-zA-Z0-9_-]+", "_", Path(m.filename).stem)[:32] or f"clip{idx}"
                (dataset_dest_dir / f"{stamp}_{idx:03d}_{safe_stem}{ext}").write_bytes(zf.read(m))
            return "dataset", False, len(audio_members)

    return "empty", False, 0


def create_rvc_api(
    storage_root: Path,
    run_convert_fn: Callable[..., bytes],
    spawn_train_fn: Callable[..., None],
    commit_volume_fn: Optional[Callable[[], None]] = None,
    reload_volume_fn: Optional[Callable[[], None]] = None,
) -> FastAPI:
    app = FastAPI(title="DJ 101 VocalCloner RVC v2 Server", version="1.1.0")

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
        files: Optional[List[UploadFile]] = File(default=None),
        file: Optional[UploadFile] = File(default=None),
        voice_name: str = Form(""),
        index_file: Optional[UploadFile] = File(default=None),
        epochs: int = Form(200),
        sample_rate: int = Form(40000),
        start_training: str = Form("true"),
    ):
        """
        Multi-file upload & training endpoint for DJ 101 VocalCloner:
        - Accepts 1 or many files (`files` or single `file`).
        - `.pth` (+ optional `.index`) or model `.zip` -> installs immediately.
        - 1 or many `.wav`/`.mp3`/`.flac` vocal stems (or a `.zip` of vocal stems) ->
          saves all stems into `/vol/datasets/<voice_id>/` and spawns async A10 GPU training
          (or stages them if `start_training=false` so users can append more batches first).
        """
        _reload()
        uploads: List[UploadFile] = []
        if files:
            uploads.extend(files)
        if file is not None:
            uploads.append(file)
        if index_file is not None:
            uploads.append(index_file)

        if not uploads:
            raise HTTPException(status_code=400, detail="No files uploaded.")

        # Read uploaded payloads once and categorize by extension
        pth_payloads: list[tuple[str, bytes]] = []
        index_payloads: list[tuple[str, bytes]] = []
        zip_payloads: list[tuple[str, bytes]] = []
        audio_payloads: list[tuple[str, str, bytes]] = []

        first_stem = ""
        for up in uploads:
            fname = Path(up.filename or "upload").name
            ext = Path(fname).suffix.lower()
            stem = Path(fname).stem
            if not first_stem and stem:
                first_stem = stem
            data = await up.read()
            if not data:
                continue
            if ext == ".pth":
                pth_payloads.append((fname, data))
            elif ext == ".index":
                index_payloads.append((fname, data))
            elif ext == ".zip":
                zip_payloads.append((fname, data))
            elif ext in ALLOWED_AUDIO_EXTS:
                audio_payloads.append((stem, ext, data))
            else:
                raise HTTPException(
                    status_code=400,
                    detail=f"Unsupported file '{fname}'. Upload .pth/.index/.zip models or .wav/.mp3/.flac vocal stems.",
                )

        if not (pth_payloads or index_payloads or zip_payloads or audio_payloads):
            raise HTTPException(status_code=400, detail="All uploaded files were empty.")

        display_name = voice_name.strip() or first_stem or "Custom Voice"
        voice_id = sanitize_voice_id(display_name)
        dest_voice_dir = voices_dir / voice_id
        dest_dataset_dir = datasets_dir / voice_id

        # Mode A: Pre-trained .pth (+ optional .index) uploaded directly
        if pth_payloads:
            dest_voice_dir.mkdir(parents=True, exist_ok=True)
            (dest_voice_dir / "model.pth").write_bytes(pth_payloads[0][1])
            has_index = False
            if index_payloads:
                (dest_voice_dir / "model.index").write_bytes(index_payloads[0][1])
                has_index = True

            meta = {
                "id": voice_id,
                "name": display_name,
                "has_index": has_index,
                "sample_rate": int(sample_rate),
                "created_at": int(time.time()),
                "source": "uploaded_model",
            }
            (dest_voice_dir / "meta.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
            _commit()

            return {
                "status": "ready",
                "voice_id": voice_id,
                "name": display_name,
                "has_index": has_index,
                "file_count": len(pth_payloads) + len(index_payloads),
                "message": f"Installed RVC v2 model '{display_name}' ({'with FAISS index' if has_index else 'weights only'}). Ready to clone!",
            }

        # Handle ZIP archives (could be either a pre-trained RVC model zip OR a zip of vocal stems)
        extracted_audio_count = 0
        for zname, zbytes in zip_payloads:
            try:
                kind, has_index, count = _inspect_and_extract_zip(zbytes, dest_voice_dir, dest_dataset_dir)
            except zipfile.BadZipFile as exc:
                raise HTTPException(status_code=400, detail=f"Invalid ZIP archive: {zname}") from exc

            if kind == "model":
                meta = {
                    "id": voice_id,
                    "name": display_name,
                    "has_index": has_index,
                    "sample_rate": int(sample_rate),
                    "created_at": int(time.time()),
                    "source": "uploaded_model_zip",
                }
                (dest_voice_dir / "meta.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
                _commit()
                return {
                    "status": "ready",
                    "voice_id": voice_id,
                    "name": display_name,
                    "has_index": has_index,
                    "file_count": 1,
                    "message": f"Installed RVC v2 model '{display_name}' from ZIP. Ready to clone!",
                }
            if kind == "dataset":
                extracted_audio_count += count

        # Mode B: Multi-sample dry vocal audio dataset -> pool all files into /vol/datasets/<voice_id>/
        if audio_payloads:
            dest_dataset_dir.mkdir(parents=True, exist_ok=True)
            stamp = int(time.time())
            for idx, (stem, ext, data) in enumerate(audio_payloads, start=1):
                safe_stem = re.sub(r"[^a-zA-Z0-9_-]+", "_", stem)[:32] or f"sample{idx}"
                (dest_dataset_dir / f"{stamp}_{idx:03d}_{safe_stem}{ext}").write_bytes(data)

        uploaded_audio_count = len(audio_payloads) + extracted_audio_count
        if uploaded_audio_count == 0:
            raise HTTPException(
                status_code=400,
                detail="No usable .pth model or audio vocal stems (.wav/.mp3/.flac) found in upload.",
            )

        total_dataset_files = sum(
            1 for p in dest_dataset_dir.iterdir() if p.is_file() and p.suffix.lower() in ALLOWED_AUDIO_EXTS
        )

        should_train = str(start_training).strip().lower() not in ("false", "0", "no")
        if not should_train:
            _commit()
            return {
                "status": "staged",
                "voice_id": voice_id,
                "name": display_name,
                "file_count": uploaded_audio_count,
                "total_dataset_files": total_dataset_files,
                "message": f"Added {uploaded_audio_count} stem(s) to '{display_name}' ({total_dataset_files} total staged).",
            }

        clamped_epochs = max(20, min(600, int(epochs)))
        sr = 48000 if int(sample_rate) >= 44100 else 40000
        job_id = f"train_{voice_id}_{uuid.uuid4().hex[:8]}"

        job_doc = {
            "job_id": job_id,
            "voice_id": voice_id,
            "name": display_name,
            "status": "queued",
            "stage": f"Queued {total_dataset_files} stem(s) for A10 GPU training...",
            "epochs": clamped_epochs,
            "sample_rate": sr,
            "file_count": total_dataset_files,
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
            "file_count": total_dataset_files,
            "message": f"Training '{display_name}' from {total_dataset_files} vocal sample(s) ({clamped_epochs} epochs) on Modal GPU...",
        }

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
