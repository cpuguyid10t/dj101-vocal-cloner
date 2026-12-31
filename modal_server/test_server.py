"""Local unit tests for the DJ 101 VocalCloner 101 Model multi-user FastAPI server."""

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
        os.environ["DJ101_API_TOKEN"] = "super_secret_dj101_admin"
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
        self.admin_auth = {"Authorization": "Bearer super_secret_dj101_admin"}

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def test_auth_required(self) -> None:
        r = self.client.get("/voices")
        self.assertEqual(r.status_code, 401)

        r_bad = self.client.get("/voices", headers={"Authorization": "Bearer wrong"})
        self.assertEqual(r_bad.status_code, 401)

        r_ok = self.client.get("/voices", headers=self.admin_auth)
        self.assertEqual(r_ok.status_code, 200)
        self.assertEqual(r_ok.json()["voices"], [])
        self.assertEqual(r_ok.json()["user"]["role"], "admin")

    def test_upload_pretrained_pth_and_index_pair_and_convert(self) -> None:
        r = self.client.post(
            "/voices/upload",
            headers=self.admin_auth,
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

        vlist = self.client.get("/voices", headers=self.admin_auth).json()["voices"]
        self.assertEqual(len(vlist), 1)
        self.assertEqual(vlist[0]["id"], "DJ_101_Lead")
        self.assertTrue(vlist[0]["has_index"])

        conv = self.client.post(
            "/convert",
            headers=self.admin_auth,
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
        self.assertEqual(self.convert_calls[0]["voice_rel_dir"], "voices/shared/DJ_101_Lead")
        self.assertTrue(self.convert_calls[0]["remove_noise"])

    def test_upload_zip_extracts_pth_and_index(self) -> None:
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as zf:
            zf.writestr("nested/singer.pth", b"PTH_BYTES")
            zf.writestr("nested/added_IVF.index", b"INDEX_BYTES")
            zf.writestr("nested/G_200.pth", b"TRAIN_CKPT_IGNORED")

        r = self.client.post(
            "/voices/upload",
            headers=self.admin_auth,
            data={"voice_name": "Florida Vocalist"},
            files={"file": ("model.zip", buf.getvalue(), "application/zip")},
        )
        self.assertEqual(r.status_code, 200)
        self.assertTrue(r.json()["has_index"])
        self.assertEqual((self.root / "voices" / "shared" / "Florida_Vocalist" / "model.pth").read_bytes(), b"PTH_BYTES")

    def test_upload_multiple_vocal_samples_and_staged_append(self) -> None:
        r1 = self.client.post(
            "/voices/upload",
            headers=self.admin_auth,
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

        r2 = self.client.post(
            "/voices/upload",
            headers=self.admin_auth,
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

        ds_files = list((self.root / "datasets" / "shared" / "My_Singer").iterdir())
        self.assertEqual(len(ds_files), 5)

        poll = self.client.get(f"/train/{data['job_id']}", headers=self.admin_auth)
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
            headers=self.admin_auth,
            data={"voice_name": "Zip Singer", "epochs": "220"},
            files={"files": ("all_vocals.zip", buf.getvalue(), "application/zip")},
        )
        self.assertEqual(r.status_code, 200)
        self.assertEqual(r.json()["status"], "training")
        self.assertEqual(r.json()["file_count"], 3)

    def test_multiuser_invites_isolation_quotas_and_revocation(self) -> None:
        # 1. Admin creates a beta invite code (max 2 users, 1 train, 2 conversions each)
        inv = self.client.post(
            "/admin/invites",
            headers=self.admin_auth,
            json={"code": "BETA-WAVE1", "max_uses": 2, "max_trains": 1, "max_conversions": 2},
        )
        self.assertEqual(inv.status_code, 200)

        # Admin also installs a shared DJ 101 house voice
        self.client.post(
            "/voices/upload",
            headers=self.admin_auth,
            data={"voice_name": "House Voice"},
            files={"files": ("house.pth", b"HOUSE_PTH", "application/octet-stream")},
        )

        # 2. Invalid invite rejected
        bad_reg = self.client.post(
            "/auth/register",
            json={"email": "stranger@test.com", "password": "password123", "invite_code": "NOPE"},
        )
        self.assertEqual(bad_reg.status_code, 403)

        # 3. Tester A and Tester B register with BETA-WAVE1
        reg_a = self.client.post(
            "/auth/register",
            json={"email": "alice@studio.com", "password": "password123", "invite_code": "BETA-WAVE1"},
        )
        self.assertEqual(reg_a.status_code, 200)
        auth_a = {"Authorization": f"Bearer {reg_a.json()['token']}"}

        reg_b = self.client.post(
            "/auth/register",
            json={"email": "bob@studio.com", "password": "password456", "invite_code": "BETA-WAVE1"},
        )
        self.assertEqual(reg_b.status_code, 200)
        auth_b = {"Authorization": f"Bearer {reg_b.json()['token']}"}

        # 3rd tester blocked because max_uses == 2
        reg_c = self.client.post(
            "/auth/register",
            json={"email": "charlie@studio.com", "password": "password789", "invite_code": "BETA-WAVE1"},
        )
        self.assertEqual(reg_c.status_code, 403)

        # 4. Alice uploads a private voice; Bob CANNOT see or convert with Alice's voice!
        up_a = self.client.post(
            "/voices/upload",
            headers=auth_a,
            data={"voice_name": "Alice Secret"},
            files={"files": ("alice.pth", b"ALICE_PTH", "application/octet-stream")},
        )
        self.assertEqual(up_a.status_code, 200)

        voices_a = [v["id"] for v in self.client.get("/voices", headers=auth_a).json()["voices"]]
        voices_b = [v["id"] for v in self.client.get("/voices", headers=auth_b).json()["voices"]]
        self.assertIn("Alice_Secret", voices_a)
        self.assertIn("House_Voice", voices_a)
        self.assertNotIn("Alice_Secret", voices_b)
        self.assertIn("House_Voice", voices_b)

        bob_steal = self.client.post(
            "/convert",
            headers=auth_b,
            data={"voice_id": "Alice_Secret"},
            files={"audio": ("t.wav", b"RIFF", "audio/wav")},
        )
        self.assertEqual(bob_steal.status_code, 404)

        # 5. Conversion quota enforcement (max 2 for Alice)
        for _ in range(2):
            ok = self.client.post(
                "/convert",
                headers=auth_a,
                data={"voice_id": "Alice_Secret"},
                files={"audio": ("t.wav", b"RIFF", "audio/wav")},
            )
            self.assertEqual(ok.status_code, 200)

        over_limit = self.client.post(
            "/convert",
            headers=auth_a,
            data={"voice_id": "Alice_Secret"},
            files={"audio": ("t.wav", b"RIFF", "audio/wav")},
        )
        self.assertEqual(over_limit.status_code, 429)

        # 6. Training quota enforcement (max 1 for Alice) + job isolation from Bob
        tr1 = self.client.post(
            "/voices/upload",
            headers=auth_a,
            data={"voice_name": "Alice Trained"},
            files={"files": ("stem.wav", b"RIFF_STEM", "audio/wav")},
        )
        self.assertEqual(tr1.status_code, 200)
        alice_job_id = tr1.json()["job_id"]

        # Bob cannot view Alice's training job
        self.assertEqual(self.client.get(f"/train/{alice_job_id}", headers=auth_b).status_code, 403)

        # Alice's 2nd training blocked by quota
        tr2 = self.client.post(
            "/voices/upload",
            headers=auth_a,
            data={"voice_name": "Alice Trained 2"},
            files={"files": ("stem2.wav", b"RIFF_STEM2", "audio/wav")},
        )
        self.assertEqual(tr2.status_code, 429)

        # 7. Admin disables Bob -> Bob's active session immediately invalidated
        dis = self.client.post(
            "/admin/users/bob@studio.com/update",
            headers=self.admin_auth,
            json={"disabled": True, "revoke_sessions": True},
        )
        self.assertEqual(dis.status_code, 200)
        self.assertEqual(self.client.get("/voices", headers=auth_b).status_code, 401)

        # 8. Alice logs out -> token rejected; logs back in -> works
        self.assertEqual(self.client.post("/auth/logout", headers=auth_a).status_code, 200)
        self.assertEqual(self.client.get("/auth/me", headers=auth_a).status_code, 401)

        relogin = self.client.post("/auth/login", json={"email": "alice@studio.com", "password": "password123"})
        self.assertEqual(relogin.status_code, 200)
        me = self.client.get("/auth/me", headers={"Authorization": f"Bearer {relogin.json()['token']}"})
        self.assertEqual(me.status_code, 200)
        self.assertEqual(me.json()["user"]["conversions_used"], 2)
        self.assertEqual(me.json()["user"]["trains_used"], 1)

    def test_path_traversal_rejected(self) -> None:
        r = self.client.post(
            "/convert",
            headers=self.admin_auth,
            data={"voice_id": "../etc/passwd"},
            files={"audio": ("take.wav", b"RIFF_DRY_WAV", "audio/wav")},
        )
        self.assertEqual(r.status_code, 400)


if __name__ == "__main__":
    unittest.main()
