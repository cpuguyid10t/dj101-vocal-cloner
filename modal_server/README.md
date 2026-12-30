# DJ 101 VocalCloner — Modal RVC v2 Server

Serverless GPU backend for **DJ 101 VocalCloner** powered by **Modal** + **Applio 3.8.1 (RVC v2)** with RMVPE pitch tracking and ContentVec embeddings.

## Architecture
- **CPU FastAPI Gateway** (`fastapi_app`): Handles auth, `/voices`, `/voices/upload`, and `/train/{job_id}` at near-zero cost without waking a GPU.
- **NVIDIA L4 GPU Inference** (`RvcInference`): Converts vocal punch-ins in ~2–5 seconds (scales to \$0 after 90s idle).
- **NVIDIA A10 GPU Training** (`train_rvc_voice_job`): Runs the full 4-stage RVC v2 training pipeline (`preprocess` → `extract` → `train` → `FAISS index`) asynchronously from a clean dry vocal `.wav` file (~5–12 min, ~\$0.15–\$0.25 per voice).

## Deploy in 4 Commands

1. **Install Modal CLI and sign in:**
   ```bash
   pip install modal
   modal setup
   ```
2. **Create your API token secret** (choose any strong password/token—you'll paste this same token into the plugin's API Key field):
   ```bash
   modal secret create dj101-auth DJ101_API_TOKEN="choose-a-strong-secret-token"
   ```
3. **Deploy to your Modal account:**
   ```bash
   modal deploy modal_server/app.py
   ```
   *(The first deploy takes a few minutes while Modal caches the CUDA + Applio 3.8.1 image and downloads RVC base weights. Subsequent deploys take seconds.)*
4. **Copy the printed endpoint URL** (looks like `https://<your-modal-user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run`) and paste it into **DJ 101 VocalCloner**:
   - **Provider:** `Custom HTTP`
   - **Custom URL:** `https://<your-modal-user>--dj101-vocal-cloner-rvc-fastapi-app.modal.run/convert`
   - **API Key:** the `DJ101_API_TOKEN` you set in step 2.

## Adding Voices (Two Ways)
Click **Upload / Train Voice** directly inside **DJ 101 VocalCloner**:
1. **Install a pre-trained RVC v2 model instantly:** Pick a `.pth` file or a `.zip` containing `.pth` + `.index`. It installs immediately and appears in **Voice Model**.
2. **Train a new singer from scratch on Modal GPU:** Pick a clean, dry, reverb-free vocal recording (`.wav`, `.mp3`, or `.flac`, ideally 5–15 minutes of expressive singing). Enter a Voice Name and Epochs (default `200`), and the plugin triggers async training on your Modal A10 GPU and shows live stage progress until the voice is ready.

## Endpoints
| Method & Path | Description |
| :--- | :--- |
| `GET /health` | Health check (no auth) |
| `GET /voices` | Lists all installed/trained RVC v2 voices |
| `POST /convert` | Converts multipart WAV (`audio`, `voice_id`, `pitch_shift`, `strength`, `remove_background_noise`) → returns WAV |
| `POST /voices/upload` | Uploads `.pth`/`.zip` for instant install OR `.wav`/`.mp3`/`.flac` to spawn async RVC v2 GPU training |
| `GET /train/{job_id}` | Returns live status/stage of an async training job |
| `DELETE /voices/{voice_id}` | Deletes a voice from the Modal Volume |
