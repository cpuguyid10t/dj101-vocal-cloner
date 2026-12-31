# DJ 101 VocalCloner — 101 Model Multi-User Backend

Serverless GPU backend for **DJ 101 VocalCloner** powered by **Modal** + **Applio 3.8.1 (RVC v2)** with RMVPE pitch tracking, ContentVec embeddings, built-in multi-user accounts, invite codes, per-user voice isolation, and usage quotas.

## Architecture
- **CPU FastAPI Gateway** (`fastapi_app`): Handles accounts (`/auth/*`), admin invite/quota management (`/admin/*`), `/voices`, `/voices/upload`, and `/train/{job_id}` at near-zero cost without waking a GPU.
- **Per-User Voice & Dataset Isolation:** Each tester's voices live in `/vol/voices/users/<user_id>/` and are invisible to other testers. Admin uploads live in `/vol/voices/shared/` as shared DJ 101 house voices visible to all testers.
- **NVIDIA L4 GPU Inference** (`RvcInference`): Converts vocal punch-ins in ~2–5 seconds (scales to \$0 after 90s idle).
- **NVIDIA A10 GPU Training** (`train_rvc_voice_job`): Runs the full 4-stage RVC v2 training pipeline (`preprocess` → `extract` → `train` → `FAISS index`) asynchronously from multi-stem dry vocals (~5–12 min, ~\$0.15–\$0.25 per voice).

## Deploy in 4 Commands

1. **Install Modal CLI and sign in:**
   ```bash
   pip install modal
   modal setup
   ```
2. **Create your admin token secret** (kept private — used only by `admin.py` to create invite codes and adjust tester quotas):
   ```bash
   modal secret create dj101-auth DJ101_API_TOKEN="choose-a-strong-admin-token"
   ```
3. **Deploy to your Modal account:**
   ```bash
   modal deploy modal_server/app.py
   ```
4. **Bake the printed URL into your GitHub Actions installers:**
   Add your deployed URL (`https://<user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run`) as a GitHub Repository Variable named **`DJ101_SERVER_URL`** under **Settings → Secrets and variables → Actions → Variables**, then re-run **Actions → Build DJ 101 VocalCloner**. Testers will never see a URL or any mention of Modal.

## Managing Beta Testers & Quotas (`admin.py`)
```bash
export DJ101_SERVER_URL="https://<user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run"
export DJ101_ADMIN_TOKEN="your-admin-token"

# Create invite codes with custom limits
python modal_server/admin.py create-invite --code DJ101-BETA --uses 10 --trains 2 --conversions 50
python modal_server/admin.py create-invite --code VIP-PRODUCER --uses 1 --trains 10 --conversions 500

# View all invite codes and registered beta testers
python modal_server/admin.py list-invites
python modal_server/admin.py list-users

# Grant a tester more access anytime (immediate, no reinstall needed)
python modal_server/admin.py set-quota mike@studio.com --trains 5 --conversions 250

# Disable / re-enable a tester (immediately revokes active sessions)
python modal_server/admin.py disable-user mike@studio.com
python modal_server/admin.py enable-user mike@studio.com
```

## Endpoints
| Method & Path | Description |
| :--- | :--- |
| `GET /health` | Health check (no auth) |
| `POST /auth/register` | Create tester account with `{email, password, invite_code}` → returns session token & quotas |
| `POST /auth/login` | Sign in with `{email, password}` → returns session token & quotas |
| `POST /auth/logout` | Revoke active session token |
| `GET /auth/me` | Return current account & remaining train/conversion quotas |
| `GET /voices` | Lists caller's private voices + shared DJ 101 library voices |
| `POST /convert` | Converts multipart WAV (`audio`, `voice_id`, `pitch_shift`, `strength`, `remove_background_noise`) → returns WAV (enforces conversion quota) |
| `POST /voices/upload` | Multi-file `.wav`/`.mp3`/`.flac` (or `.pth`/`.index`/`.zip`) upload & async A10 GPU training (enforces training quota) |
| `GET /train/{job_id}` | Returns live status/stage of caller's training job |
| `DELETE /voices/{voice_id}` | Deletes caller's own voice |
| `POST/GET/DELETE /admin/invites` | Admin invite code management (requires `DJ101_API_TOKEN`) |
| `GET /admin/users` & `POST /admin/users/{email}/update` | Admin tester listing, quota upgrades, and account disable/revoke |
