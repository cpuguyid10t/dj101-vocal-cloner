"""Local unit tests for the DJ 101 Modal RVC v2 FastAPI gateway."""

from __future__ import annotations

import io
import os
import tempfile
import unittest
import zipfile
from pathlib import Path

from fastapi.testclient import TestClient

from api_core import create_rvc_api


class RvcServerApiTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        os.environ["DJ101_API_TOKEN"] = "super_secret_dj101_token"
        self.spawned_jobs = []
        self.convert_calls = []

        def fake_convert(**kwargs) -> bytes:
            self.convert_calls.append(kwargs)
            return b"RIFF\x24\x00\x00\x00WAVEfmt "  # mock WAV header bytes

        def fake_spawn(**kwargs) -> None:
            self.spawned_jobs.append(kwargs)

        app = create_rvc_api(
            storage_root=self.root,
            run_convert_fn=fake_convert,
            spawn_train_fn=fake_spawn,
        )
        self.client = TestClient(app)
        self.auth = {"Authorization": "Bearer super_secret_dj101_token"}

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def test_auth_required(self) -> None:
        r = self.client.get("/voices")
        self.assertEqual(r.status_code, 401)

        r_bad = self.client.get("/voices", headers={"Authorization": "Bearer wrong"})
        self.assertEqual(r_bad.status_code, 403)

        r_ok = self.client.get("/voices", headers=self.auth)
        self.assertEqual(r_ok.status_code, 200)
        self.assertEqual(r_ok.json(), {"voices": []})

    def test_upload_pretrained_pth_and_convert(self) -> None:
        r = self.client.post(
            "/voices/upload",
            headers=self.auth,
            data={"voice_name": "DJ 101 Lead"},
            files={"file": ("dj101.pth", b"FAKE_PTH_WEIGHTS", "application/octet-stream")},
        )
        self.assertEqual(r.status_code, 200)
        body = r.json()
        self.assertEqual(body["status"], "ready")
        self.assertEqual(body["voice_id"], "DJ_101_Lead")

        # Voice now appears in /voices
        vlist = self.client.get("/voices", headers=self.auth).json()["voices"]
        self.assertEqual(len(vlist), 1)
        self.assertEqual(vlist[0]["id"], "DJ_101_Lead")

        # Convert audio using that voice
        conv = self.client.post(
            "/convert",
            headers=self.auth,
            data={
                "voice_id": "DJ_101_Lead",
                "pitch_shift": "2",
                "strength": "0.45",
                "remove_background_noise": "true",
            },
            files={"audio": ("take.wav", b"RIFF_DRY_WAV", "audio/wav")},
        )
        self.assertEqual(conv.status_code, 200)
        self.assertEqual(conv.headers["content-type"], "audio/wav")
        self.assertEqual(len(self.convert_calls), 1)
        self.assertEqual(self.convert_calls[0]["pitch_shift"], 2)
        self.assertTrue(self.convert_calls[0]["remove_noise"])

    def test_upload_zip_extracts_pth_and_index(self) -> None:
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as zf:
            zf.writestr("nested/singer.pth", b"PTH_BYTES")
            zf.writestr("nested/added_IVF.index", b"INDEX_BYTES")
            zf.writestr("nested/G_200.pth", b"TRAIN_CKPT_IGNORED")

        r = self.client.post(
            "/voices/upload",
            headers=self.auth,
            data={"voice_name": "Florida Vocalist"},
            files={"file": ("model.zip", buf.getvalue(), "application/zip")},
        )
        self.assertEqual(r.status_code, 200)
        self.assertTrue(r.json()["has_index"])
        self.assertEqual((self.root / "voices" / "Florida_Vocalist" / "model.pth").read_bytes(), b"PTH_BYTES")

    def test_upload_wav_triggers_async_training_and_status_poll(self) -> None:
        r = self.client.post(
            "/voices/upload",
            headers=self.auth,
            data={"voice_name": "My Singer", "epochs": "150"},
            files={"file": ("clean_acapella.wav", b"RIFF_DATASET_WAV", "audio/wav")},
        )
        self.assertEqual(r.status_code, 200)
        data = r.json()
        self.assertEqual(data["status"], "training")
        self.assertEqual(len(self.spawned_jobs), 1)
        self.assertEqual(self.spawned_jobs[0]["epochs"], 150)

        poll = self.client.get(f"/train/{data['job_id']}", headers=self.auth)
        self.assertEqual(poll.status_code, 200)
        self.assertEqual(poll.json()["status"], "queued")

    def test_path_traversal_rejected(self) -> None:
        r = self.client.post(
            "/convert",
            headers=self.auth,
            data={"voice_id": "../etc/passwd"},
            files={"audio": ("take.wav", b"RIFF_DRY_WAV", "audio/wav")},
        )
        self.assertEqual(r.status_code, 400)


if __name__ == "__main__":
    unittest.main()
