"""Core FastAPI application for the DJ 101 VocalCloner 101 Model server.

Supports:
- Built-in multi-user Email + Password accounts with Invite Codes (stored on the persistent Volume)
- Per-user private voice & dataset isolation + optional shared DJ 101 house voices
- Per-user training & conversion quotas with admin override/revocation
- Backward-compatible master admin Bearer token (`DJ101_API_TOKEN`)
- Zero third-party hosting terms exposed in user-facing messages
"""

from __future__ import annotations

import hashlib
import hmac
import io
import json
import os
import re
import secrets
import shutil
import time
import uuid
import zipfile
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional

from fastapi import Depends, FastAPI, File, Form, Header, HTTPException, Response, UploadFile
from pydantic import BaseModel

VOICE_ID_RE = re.compile(r"^[a-zA-Z0-9][a-zA-Z0-9_-]{0,47}$")
EMAIL_RE = re.compile(r"^[^@\s]+@[^@\s]+\.[^@\s]+$")
INVITE_CODE_RE = re.compile(r"^[A-Z0-9][A-Z0-9_-]{2,31}$")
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


def _normalize_email(raw: str) -> str:
    email = (raw or "").strip().lower()
    if not EMAIL_RE.match(email) or len(email) > 120:
        raise HTTPException(status_code=400, detail="Please enter a valid email address.")
    return email


def _hash_password(password: str, salt_hex: Optional[str] = None) -> str:
    salt = bytes.fromhex(salt_hex) if salt_hex else secrets.token_bytes(16)
    dk = hashlib.scrypt(password.encode("utf-8"), salt=salt, n=2**14, r=8, p=1, dklen=32)
    return f"scrypt${salt.hex()}${dk.hex()}"


def _verify_password(password: str, stored_hash: str) -> bool:
    try:
        scheme, salt_hex, expected_hex = stored_hash.split("$", 2)
        if scheme != "scrypt":
            return False
        candidate = _hash_password(password, salt_hex=salt_hex)
        return hmac.compare_digest(candidate, stored_hash)
    except Exception:
        return False


def _hash_token(raw_token: str) -> str:
    return hashlib.sha256(raw_token.encode("utf-8")).hexdigest()


class RegisterRequest(BaseModel):
    email: str
    password: str
    invite_code: str


class LoginRequest(BaseModel):
    email: str
    password: str


class CreateInviteRequest(BaseModel):
    code: Optional[str] = None
    max_uses: int = 5
    max_trains: int = 2
    max_conversions: int = 50
    note: str = ""


class UpdateUserRequest(BaseModel):
    disabled: Optional[bool] = None
    max_trains: Optional[int] = None
    max_conversions: Optional[int] = None
    revoke_sessions: bool = False


class AuthStore:
    """Atomic JSON store for users, sessions, and beta invite codes on the persistent Volume."""

    def __init__(self, auth_dir: Path):
        self.auth_dir = auth_dir
        self.auth_dir.mkdir(parents=True, exist_ok=True)
        self.store_path = self.auth_dir / "store.json"

    def load(self) -> Dict[str, Any]:
        if not self.store_path.exists():
            return {"users": {}, "sessions": {}, "invites": {}}
        try:
            data = json.loads(self.store_path.read_text(encoding="utf-8"))
        except Exception:
            data = {}
        data.setdefault("users", {})
        data.setdefault("sessions", {})
        data.setdefault("invites", {})
        return data

    def save(self, data: Dict[str, Any]) -> None:
        self.auth_dir.mkdir(parents=True, exist_ok=True)
        tmp_path = self.auth_dir / f".store.{uuid.uuid4().hex}.tmp"
        tmp_path.write_text(json.dumps(data, indent=2), encoding="utf-8")
        os.replace(tmp_path, self.store_path)


def _public_user_view(user: Dict[str, Any]) -> Dict[str, Any]:
    return {
        "user_id": user["user_id"],
        "email": user["email"],
        "role": user.get("role", "user"),
        "disabled": bool(user.get("disabled", False)),
        "trains_used": int(user.get("trains_used", 0)),
        "max_trains": int(user.get("max_trains", 2)),
        "conversions_used": int(user.get("conversions_used", 0)),
        "max_conversions": int(user.get("max_conversions", 50)),
    }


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
    app = FastAPI(title="DJ 101 VocalCloner 101 Model Server", version="2.0.0")

    voices_dir = storage_root / "voices"
    shared_voices_dir = voices_dir / "shared"
    user_voices_root = voices_dir / "users"
    datasets_dir = storage_root / "datasets"
    jobs_dir = storage_root / "jobs"
    auth_store = AuthStore(storage_root / "auth")

    for d in (voices_dir, shared_voices_dir, user_voices_root, datasets_dir, jobs_dir):
        d.mkdir(parents=True, exist_ok=True)

    def _reload() -> None:
        if reload_volume_fn is not None:
            reload_volume_fn()

    def _commit() -> None:
        if commit_volume_fn is not None:
            commit_volume_fn()

    def _get_master_token() -> str:
        return os.environ.get("DJ101_API_TOKEN", "").strip()

    def _admin_principal() -> Dict[str, Any]:
        return {
            "user_id": "admin",
            "email": "admin@dj101",
            "role": "admin",
            "disabled": False,
            "trains_used": 0,
            "max_trains": 999999,
            "conversions_used": 0,
            "max_conversions": 999999,
            "_raw_token_hash": None,
        }

    def get_current_user(authorization: Optional[str] = Header(default=None)) -> Dict[str, Any]:
        _reload()
        master = _get_master_token()
        if not authorization:
            if not master:
                return _admin_principal()
            raise HTTPException(status_code=401, detail="Please sign in to your DJ 101 account.")

        if not authorization.startswith("Bearer "):
            raise HTTPException(status_code=401, detail="Missing Bearer authentication token.")

        provided = authorization[len("Bearer ") :].strip()
        if not provided:
            raise HTTPException(status_code=401, detail="Please sign in to your DJ 101 account.")

        # 1. Master admin token
        if master and hmac.compare_digest(provided, master):
            return _admin_principal()

        # 2. User session token
        store = auth_store.load()
        thash = _hash_token(provided)
        sess = store["sessions"].get(thash)
        if not sess:
            raise HTTPException(status_code=401, detail="Session expired or invalid. Please sign in again.")

        email = sess.get("email", "")
        user = store["users"].get(email)
        if not user:
            raise HTTPException(status_code=401, detail="Account not found. Please sign in again.")
        if user.get("disabled"):
            raise HTTPException(status_code=403, detail="This beta account has been disabled.")

        principal = dict(user)
        principal["_raw_token_hash"] = thash
        return principal

    def require_admin(user: Dict[str, Any] = Depends(get_current_user)) -> Dict[str, Any]:
        if user.get("role") != "admin":
            raise HTTPException(status_code=403, detail="Admin privileges required.")
        return user

    def _scan_voice_folder(folder: Path, scope: str, seen_ids: set[str]) -> List[Dict[str, Any]]:
        found: List[Dict[str, Any]] = []
        if not folder.exists():
            return found
        for entry in sorted(folder.iterdir()):
            if not entry.is_dir() or entry.name in ("users", "shared"):
                continue
            if entry.name in seen_ids:
                continue
            if not (entry / "model.pth").exists():
                continue
            meta_path = entry / "meta.json"
            meta = {}
            if meta_path.exists():
                try:
                    meta = json.loads(meta_path.read_text(encoding="utf-8"))
                except Exception:
                    meta = {}
            seen_ids.add(entry.name)
            found.append(
                {
                    "id": entry.name,
                    "name": meta.get("name", entry.name),
                    "has_index": (entry / "model.index").exists(),
                    "epochs": meta.get("epochs"),
                    "sample_rate": meta.get("sample_rate", 40000),
                    "created_at": meta.get("created_at"),
                    "scope": scope,
                }
            )
        return found

    def _resolve_voice_for_user(user: Dict[str, Any], safe_id: str) -> Optional[Path]:
        # 1. User's own private folder (or admin's shared folder)
        if user["role"] != "admin":
            private_dir = user_voices_root / user["user_id"] / safe_id
            if (private_dir / "model.pth").exists():
                return private_dir

        # 2. Shared DJ 101 house voices
        shared_dir = shared_voices_dir / safe_id
        if (shared_dir / "model.pth").exists():
            return shared_dir

        # 3. Legacy top-level voices/<id> (treated as shared)
        legacy_dir = voices_dir / safe_id
        if (legacy_dir / "model.pth").exists():
            return legacy_dir

        # 4. Admin can also resolve any user's voice if needed? Keep scoped to shared+legacy by default.
        return None

    def _voice_and_dataset_dirs_for_upload(user: Dict[str, Any], voice_id: str, make_shared: bool) -> tuple[Path, Path, str]:
        if user["role"] == "admin" and make_shared:
            return (
                shared_voices_dir / voice_id,
                datasets_dir / "shared" / voice_id,
                f"shared_{voice_id}",
            )
        if user["role"] == "admin":
            # Admin default uploads go to shared house voices so all testers can use DJ 101 house models
            return (
                shared_voices_dir / voice_id,
                datasets_dir / "shared" / voice_id,
                f"shared_{voice_id}",
            )
        uid = user["user_id"]
        return (
            user_voices_root / uid / voice_id,
            datasets_dir / "users" / uid / voice_id,
            f"{uid}_{voice_id}",
        )

    # =========================================================================
    # Public & Auth Endpoints
    # =========================================================================

    @app.get("/health")
    def health():
        return {"status": "ok", "engine": "dj101-101-model-v2"}

    @app.post("/auth/register")
    def register(req: RegisterRequest):
        _reload()
        email = _normalize_email(req.email)
        password = req.password or ""
        if len(password) < 8:
            raise HTTPException(status_code=400, detail="Password must be at least 8 characters.")
        code = (req.invite_code or "").strip().upper()
        if not code:
            raise HTTPException(status_code=400, detail="An invite code is required for beta access.")

        store = auth_store.load()
        if email in store["users"]:
            raise HTTPException(status_code=409, detail="An account with this email already exists. Please sign in.")

        invite = store["invites"].get(code)
        if not invite or not invite.get("active", True):
            raise HTTPException(status_code=403, detail="Invalid or expired invite code.")
        if int(invite.get("used_count", 0)) >= int(invite.get("max_uses", 1)):
            raise HTTPException(status_code=403, detail="This invite code has reached its usage limit.")

        user_id = f"u_{uuid.uuid4().hex[:12]}"
        user = {
            "user_id": user_id,
            "email": email,
            "password_hash": _hash_password(password),
            "role": "user",
            "disabled": False,
            "invite_code": code,
            "max_trains": int(invite.get("max_trains", 2)),
            "trains_used": 0,
            "max_conversions": int(invite.get("max_conversions", 50)),
            "conversions_used": 0,
            "created_at": int(time.time()),
        }
        store["users"][email] = user
        invite["used_count"] = int(invite.get("used_count", 0)) + 1

        raw_token = f"dj101_s_{secrets.token_urlsafe(32)}"
        store["sessions"][_hash_token(raw_token)] = {
            "email": email,
            "user_id": user_id,
            "created_at": int(time.time()),
        }
        auth_store.save(store)
        _commit()

        return {"token": raw_token, "user": _public_user_view(user)}

    @app.post("/auth/login")
    def login(req: LoginRequest):
        _reload()
        email = _normalize_email(req.email)
        password = req.password or ""
        store = auth_store.load()
        user = store["users"].get(email)
        if not user or not _verify_password(password, user.get("password_hash", "")):
            raise HTTPException(status_code=401, detail="Invalid email or password.")
        if user.get("disabled"):
            raise HTTPException(status_code=403, detail="This beta account has been disabled.")

        raw_token = f"dj101_s_{secrets.token_urlsafe(32)}"
        store["sessions"][_hash_token(raw_token)] = {
            "email": email,
            "user_id": user["user_id"],
            "created_at": int(time.time()),
        }
        auth_store.save(store)
        _commit()

        return {"token": raw_token, "user": _public_user_view(user)}

    @app.post("/auth/logout")
    def logout(user: Dict[str, Any] = Depends(get_current_user)):
        thash = user.get("_raw_token_hash")
        if thash:
            store = auth_store.load()
            if thash in store["sessions"]:
                del store["sessions"][thash]
                auth_store.save(store)
                _commit()
        return {"status": "signed_out"}

    @app.get("/auth/me")
    def auth_me(user: Dict[str, Any] = Depends(get_current_user)):
        return {"user": _public_user_view(user)}

    # =========================================================================
    # Admin Invite & Beta Tester Management Endpoints
    # =========================================================================

    @app.post("/admin/invites")
    def create_invite(req: CreateInviteRequest, _admin: Dict[str, Any] = Depends(require_admin)):
        _reload()
        code = (req.code or f"DJ101-{secrets.token_hex(3)}").strip().upper()
        if not INVITE_CODE_RE.match(code):
            raise HTTPException(status_code=400, detail="Invite code must be 3-32 uppercase letters, digits, '-' or '_'.")
        store = auth_store.load()
        store["invites"][code] = {
            "code": code,
            "max_uses": max(1, int(req.max_uses)),
            "used_count": int(store["invites"].get(code, {}).get("used_count", 0)),
            "max_trains": max(0, int(req.max_trains)),
            "max_conversions": max(0, int(req.max_conversions)),
            "note": req.note.strip(),
            "active": True,
            "created_at": int(time.time()),
        }
        auth_store.save(store)
        _commit()
        return {"invite": store["invites"][code]}

    @app.get("/admin/invites")
    def list_invites(_admin: Dict[str, Any] = Depends(require_admin)):
        _reload()
        store = auth_store.load()
        return {"invites": list(store["invites"].values())}

    @app.delete("/admin/invites/{code}")
    def deactivate_invite(code: str, _admin: Dict[str, Any] = Depends(require_admin)):
        _reload()
        key = code.strip().upper()
        store = auth_store.load()
        if key not in store["invites"]:
            raise HTTPException(status_code=404, detail="Invite code not found.")
        store["invites"][key]["active"] = False
        auth_store.save(store)
        _commit()
        return {"status": "deactivated", "code": key}

    @app.get("/admin/users")
    def list_users(_admin: Dict[str, Any] = Depends(require_admin)):
        _reload()
        store = auth_store.load()
        users = [_public_user_view(u) for u in store["users"].values()]
        return {"users": users}

    @app.post("/admin/users/{email}/update")
    def update_user(email: str, req: UpdateUserRequest, _admin: Dict[str, Any] = Depends(require_admin)):
        _reload()
        norm_email = _normalize_email(email)
        store = auth_store.load()
        user = store["users"].get(norm_email)
        if not user:
            raise HTTPException(status_code=404, detail="User not found.")

        if req.disabled is not None:
            user["disabled"] = bool(req.disabled)
        if req.max_trains is not None:
            user["max_trains"] = max(0, int(req.max_trains))
        if req.max_conversions is not None:
            user["max_conversions"] = max(0, int(req.max_conversions))
        if req.revoke_sessions or req.disabled:
            store["sessions"] = {
                k: v for k, v in store["sessions"].items() if v.get("email") != norm_email
            }

        auth_store.save(store)
        _commit()
        return {"user": _public_user_view(user)}

    # =========================================================================
    # Scoped Voice Listing, Conversion, Upload & Training Endpoints
    # =========================================================================

    @app.get("/voices")
    def list_voices(user: Dict[str, Any] = Depends(get_current_user)):
        seen: set[str] = set()
        voices: List[Dict[str, Any]] = []
        if user["role"] != "admin":
            voices.extend(_scan_voice_folder(user_voices_root / user["user_id"], "private", seen))
        voices.extend(_scan_voice_folder(shared_voices_dir, "shared", seen))
        voices.extend(_scan_voice_folder(voices_dir, "shared", seen))
        return {"voices": voices, "user": _public_user_view(user)}

    @app.post("/convert")
    async def convert_vocal(
        audio: UploadFile = File(...),
        voice_id: str = Form(...),
        pitch_shift: int = Form(0),
        strength: float = Form(0.5),
        remove_background_noise: str = Form("false"),
        protect: float = Form(0.35),
        volume_envelope: float = Form(0.25),
        user: Dict[str, Any] = Depends(get_current_user),
    ):
        safe_id = validate_existing_voice_id(voice_id.strip())
        voice_dir = _resolve_voice_for_user(user, safe_id)
        if voice_dir is None:
            raise HTTPException(
                status_code=404,
                detail=f"Voice '{safe_id}' not found. Train a voice or pick one from Voice Model first.",
            )

        # Enforce per-user conversion quota
        if user["role"] != "admin":
            if int(user.get("conversions_used", 0)) >= int(user.get("max_conversions", 50)):
                raise HTTPException(
                    status_code=429,
                    detail=f"Beta conversion limit reached ({user['conversions_used']}/{user['max_conversions']}). Contact DJ 101 to add more credits.",
                )

        audio_bytes = await audio.read()
        if not audio_bytes:
            raise HTTPException(status_code=400, detail="Uploaded audio file is empty.")

        clamped_pitch = max(-24, min(24, int(pitch_shift)))
        clamped_index_rate = max(0.0, min(1.0, float(strength)))
        clamped_protect = max(0.0, min(0.5, float(protect)))
        clamped_rms = max(0.0, min(1.0, float(volume_envelope)))
        cleanup = str(remove_background_noise).strip().lower() in ("true", "1", "yes")
        voice_rel_dir = str(voice_dir.relative_to(storage_root)).replace("\\", "/")

        try:
            out_wav = run_convert_fn(
                audio_bytes=audio_bytes,
                voice_id=safe_id,
                voice_rel_dir=voice_rel_dir,
                pitch_shift=clamped_pitch,
                index_rate=clamped_index_rate,
                protect=clamped_protect,
                volume_envelope=clamped_rms,
                remove_noise=cleanup,
            )
        except Exception as exc:
            raise HTTPException(status_code=500, detail=f"Voice conversion failed: {exc}") from exc

        if user["role"] != "admin":
            store = auth_store.load()
            u = store["users"].get(user["email"])
            if u is not None:
                u["conversions_used"] = int(u.get("conversions_used", 0)) + 1
                auth_store.save(store)
                _commit()

        return Response(content=out_wav, media_type="audio/wav")

    @app.post("/voices/upload")
    async def upload_or_train_voice(
        files: Optional[List[UploadFile]] = File(default=None),
        file: Optional[UploadFile] = File(default=None),
        voice_name: str = Form(""),
        index_file: Optional[UploadFile] = File(default=None),
        epochs: int = Form(200),
        sample_rate: int = Form(40000),
        start_training: str = Form("true"),
        shared: str = Form("false"),
        user: Dict[str, Any] = Depends(get_current_user),
    ):
        """
        Multi-file upload & training endpoint for DJ 101 VocalCloner (isolated per user):
        - `.pth` (+ optional `.index`) or model `.zip` -> installs immediately.
        - 1 or many `.wav`/`.mp3`/`.flac` vocal stems (or a `.zip` of vocal stems) ->
          stages stems and optionally spawns async GPU training.
        """
        uploads: List[UploadFile] = []
        if files:
            uploads.extend(files)
        if file is not None:
            uploads.append(file)
        if index_file is not None:
            uploads.append(index_file)

        if not uploads:
            raise HTTPException(status_code=400, detail="No files uploaded.")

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
        make_shared = str(shared).strip().lower() in ("true", "1", "yes")
        dest_voice_dir, dest_dataset_dir, model_slug = _voice_and_dataset_dirs_for_upload(
            user, voice_id, make_shared
        )

        # Mode A: Pre-trained .pth (+ optional .index)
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
                "owner_id": user["user_id"],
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
                "message": f"Installed 101 Model '{display_name}' ({'with retrieval index' if has_index else 'weights only'}). Ready to clone!",
            }

        # ZIP archives (pre-trained model zip OR vocal stem zip)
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
                    "owner_id": user["user_id"],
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
                    "message": f"Installed 101 Model '{display_name}' from ZIP. Ready to clone!",
                }
            if kind == "dataset":
                extracted_audio_count += count

        # Mode B: Multi-sample dry vocal audio dataset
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
                detail="No usable model or audio vocal stems (.wav/.mp3/.flac) found in upload.",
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

        # Enforce per-user training quota right before spawning GPU training
        if user["role"] != "admin":
            if int(user.get("trains_used", 0)) >= int(user.get("max_trains", 2)):
                raise HTTPException(
                    status_code=429,
                    detail=f"Beta voice training limit reached ({user['trains_used']}/{user['max_trains']}). Contact DJ 101 to add more slots.",
                )

        clamped_epochs = max(20, min(600, int(epochs)))
        sr = 48000 if int(sample_rate) >= 44100 else 40000
        job_id = f"train_{voice_id}_{uuid.uuid4().hex[:8]}"
        voice_rel_dir = str(dest_voice_dir.relative_to(storage_root)).replace("\\", "/")
        dataset_rel_dir = str(dest_dataset_dir.relative_to(storage_root)).replace("\\", "/")

        job_doc = {
            "job_id": job_id,
            "voice_id": voice_id,
            "owner_id": user["user_id"],
            "name": display_name,
            "status": "queued",
            "stage": f"Queued {total_dataset_files} stem(s) for 101 Model training...",
            "epochs": clamped_epochs,
            "sample_rate": sr,
            "file_count": total_dataset_files,
            "created_at": int(time.time()),
            "error": None,
        }
        (jobs_dir / f"{job_id}.json").write_text(json.dumps(job_doc, indent=2), encoding="utf-8")

        if user["role"] != "admin":
            store = auth_store.load()
            u = store["users"].get(user["email"])
            if u is not None:
                u["trains_used"] = int(u.get("trains_used", 0)) + 1
                auth_store.save(store)

        _commit()

        spawn_train_fn(
            job_id=job_id,
            voice_id=voice_id,
            model_slug=model_slug,
            voice_rel_dir=voice_rel_dir,
            dataset_rel_dir=dataset_rel_dir,
            owner_id=user["user_id"],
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
            "message": f"Training '{display_name}' from {total_dataset_files} vocal sample(s) ({clamped_epochs} epochs)...",
        }

    @app.get("/train/{job_id}")
    def get_training_status(job_id: str, user: Dict[str, Any] = Depends(get_current_user)):
        if not VOICE_ID_RE.match(job_id):
            raise HTTPException(status_code=400, detail="Invalid job_id.")
        job_path = jobs_dir / f"{job_id}.json"
        if not job_path.exists():
            raise HTTPException(status_code=404, detail="Training job not found.")
        job = json.loads(job_path.read_text(encoding="utf-8"))
        if user["role"] != "admin" and job.get("owner_id") != user["user_id"]:
            raise HTTPException(status_code=403, detail="Access denied for this training job.")
        return job

    @app.delete("/voices/{voice_id}")
    def delete_voice(voice_id: str, user: Dict[str, Any] = Depends(get_current_user)):
        safe_id = validate_existing_voice_id(voice_id)
        if user["role"] == "admin":
            candidates = [shared_voices_dir / safe_id, voices_dir / safe_id]
        else:
            candidates = [user_voices_root / user["user_id"] / safe_id]

        target = next((c for c in candidates if c.exists()), None)
        if target is None:
            raise HTTPException(status_code=404, detail="Voice not found.")
        shutil.rmtree(target, ignore_errors=True)
        _commit()
        return {"status": "deleted", "voice_id": safe_id}

    return app
