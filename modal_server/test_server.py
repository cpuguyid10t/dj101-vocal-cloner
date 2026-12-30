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

    def test_upload_pretrained_pth_and_index_pair_and_convert(self) -> None:
        r = self.client.post(
            "/voices/upload",
            headers=self.auth,
            data={"voice_name": "DJ 101 Lead"},
            files=[
                ("files", ("dj101.pth", b"FAKE_PTH_WEIGHTS", "application/octet-stream")),
                ("files", ("dj101.index", b"FAKE_FAISS_INDEX", "application/octet-stream")),
            ],
        )
        self.assertEqual(r.status_code, 200)
        body = r.json()
        self.assertEqual(body["status"], "ready")
        self.assertEqual(body["voice_id"], "DJ_101_Lead")
        self.assertTrue(body["has_index"])

        vlist = self.client.get("/voices", headers=self.auth).json()["voices"]
        self.assertEqual(len(vlist), 1)
        self.assertEqual(vlist[0]["id"], "DJ_101_Lead")
        self.assertTrue(vlist[0]["has_index"])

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

    def test_upload_multiple_vocal_samples_and_staged_append(self) -> None:
        # First batch staged without starting training yet
        r1 = self.client.post(
            "/voices/upload",
            headers=self.auth,
            data={"voice_name": "My Singer", "start_training": "false"},
            files=[
                ("files", ("verse1.wav", b"RIFF_VERSE_1", "audio/wav")),
                ("files", ("chorus1.wav", b"RIFF_CHORUS_1", "audio/wav")),
            ],
        )
        self.assertEqual(r1.status_code, 200)
        self.assertEqual(r1.json()["status"], "staged")
        self.assertEqual(r1.json()["total_dataset_files"], 2)
        self.assertEqual(len(self.spawned_jobs), 0)

        # Second batch appends 3 more stems and starts training all 5 together
        r2 = self.client.post(
            "/voices/upload",
            headers=self.auth,
            data={"voice_name": "My Singer", "epochs": "180", "start_training": "true"},
            files=[
                ("files", ("verse2.wav", b"RIFF_VERSE_2", "audio/wav")),
                ("files", ("bridge.flac", b"fLaC_BRIDGE", "audio/flac")),
                ("files", ("outro.mp3", b"ID3_OUTRO", "audio/mpeg")),
            ],
        )
        self.assertEqual(r2.status_code, 200)
        data = r2.json()
        self.assertEqual(data["status"], "training")
        self.assertEqual(data["file_count"], 5)
        self.assertEqual(len(self.spawned_jobs), 1)
        self.assertEqual(self.spawned_jobs[0]["epochs"], 180)

        ds_files = list((self.root / "datasets" / "My_Singer").iterdir())
        self.assertEqual(len(ds_files), 5)

        poll = self.client.get(f"/train/{data['job_id']}", headers=self.auth)
        self.assertEqual(poll.status_code, 200)
        self.assertEqual(poll.json()["file_count"], 5)

    def test_upload_zip_of_vocal_stems_triggers_training(self) -> None:
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as zf:
            zf.writestr("stems/take1.wav", b"RIFF_1")
            zf.writestr("stems/take2.wav", b"RIFF_2")
            zf.writestr("stems/take3.mp3", b"ID3_3")

        r = self.client.post(
            "/voices/upload",
            headers=self.auth,
            data={"voice_name": "Zip Singer", "epochs": "220"},
            files={"files": ("all_vocals.zip", buf.getvalue(), "application/zip")},
        )
        self.assertEqual(r.status_code, 200)
        self.assertEqual(r.json()["status"], "training")
        self.assertEqual(r.json()["file_count"], 3)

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
