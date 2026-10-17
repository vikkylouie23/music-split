from __future__ import annotations

import json
import tempfile
import threading
import time
import unittest
import urllib.request
from pathlib import Path
from unittest.mock import patch

from guitar_stem_split.model_pool import ModelPool
from guitar_stem_split.worker import PipelineServer, _build_config, _build_runtime


class ModelPoolTests(unittest.TestCase):
    def test_demucs_model_loaded_once(self) -> None:
        pool = ModelPool()
        with patch("demucs.pretrained.get_model", return_value=object()) as get_model:
            first = pool.get_demucs_model("htdemucs_6s")
            second = pool.get_demucs_model("htdemucs_6s")
        self.assertIs(first, second)
        self.assertEqual(get_model.call_count, 1)
        self.assertEqual(pool.load_count, 1)
        self.assertEqual(pool.stats()["demucs_models"], ["htdemucs_6s"])

    def test_clear_releases_cached_models(self) -> None:
        pool = ModelPool()
        with patch("demucs.pretrained.get_model", return_value=object()):
            pool.get_demucs_model("htdemucs_6s")
        self.assertEqual(pool.stats()["demucs_models"], ["htdemucs_6s"])
        released = pool.clear()
        self.assertEqual(released, 1)
        self.assertEqual(pool.stats()["demucs_models"], [])
        self.assertEqual(pool.clear(), 0)

    def test_bandsplit_separator_loaded_once_per_key(self) -> None:
        pool = ModelPool()
        from guitar_stem_split.config import AppConfig, RuntimeOptions
        from guitar_stem_split.one_click import resolve_preset
        from guitar_stem_split.status import StatusReporter

        config = AppConfig()
        preset = resolve_preset("balanced")
        with patch("guitar_stem_split.models.bandsplit_rnn.BandSplitSeparator") as separator_cls:
            first = pool.get_bandsplit_separator(config, preset, StatusReporter(None), "cpu", "wav", 192)
            second = pool.get_bandsplit_separator(config, preset, StatusReporter(None), "cpu", "wav", 192)
        self.assertIs(first, second)
        self.assertEqual(separator_cls.call_count, 1)


class WorkerOptionTests(unittest.TestCase):
    def test_build_runtime_passes_known_fields_only(self) -> None:
        runtime = _build_runtime(
            {"device": "cpu", "output_format": "wav", "process_mode": "full", "unrelated": "ignored"}
        )
        self.assertEqual(runtime.device, "cpu")
        self.assertEqual(runtime.output_format, "wav")
        self.assertEqual(runtime.process_mode, "full")

    def test_build_config_applies_overrides(self) -> None:
        config = _build_config({"demucs_model": "htdemucs", "mvsep_model_type": 7})
        self.assertEqual(config.model.demucs_model_name, "htdemucs")
        self.assertEqual(config.model.mvsep_lead_rhythm_model_type, 7)
        self.assertEqual(config.model.stem_separator_backend, "demucs")


class PipelineServerTests(unittest.TestCase):
    def _start_server(self, runner) -> tuple[PipelineServer, Path]:
        temp_dir = Path(tempfile.mkdtemp())
        server = PipelineServer("127.0.0.1", 0, temp_dir, runner=runner)
        server.start()
        self.addCleanup(server.shutdown)
        return server, temp_dir

    def _post_job(self, server: PipelineServer, payload: dict) -> dict:
        request = urllib.request.Request(
            f"http://127.0.0.1:{server.bound_port}/jobs",
            data=json.dumps(payload).encode("utf-8"),
            method="POST",
            headers={"Content-Type": "application/json"},
        )
        with urllib.request.urlopen(request, timeout=10) as response:
            return json.loads(response.read())

    def _get(self, server: PipelineServer, path: str) -> dict:
        with urllib.request.urlopen(f"http://127.0.0.1:{server.bound_port}{path}", timeout=10) as response:
            return json.loads(response.read())

    def test_job_runs_and_reports_final_state(self) -> None:
        runner_result = {"summary": {"total_seconds": 1}}

        def fake_runner(job_dir: Path, payload: dict) -> dict:
            status_path = job_dir / f"{payload['job_id']}.status.json"
            status_path.write_text(
                json.dumps({"progress": 0.42, "phase": "stage-1", "message": "working"}),
                encoding="utf-8",
            )
            return runner_result

        server, _ = self._start_server(fake_runner)
        accepted = self._post_job(server, {"input": "/tmp/in.mp3", "output": "/tmp/out", "device": "cpu"})
        job_id = accepted["id"]
        self.assertEqual(accepted["state"], "queued")

        deadline = time.time() + 10
        snapshot = {}
        while time.time() < deadline:
            snapshot = self._get(server, f"/jobs/{job_id}")
            if snapshot["state"] == "done":
                break
            time.sleep(0.05)
        self.assertEqual(snapshot["state"], "done")
        self.assertEqual(snapshot["progress"], 0.42)
        self.assertEqual(snapshot["phase"], "stage-1")
        self.assertEqual(snapshot["manifest"], runner_result)
        self.assertEqual(self._get(server, "/health")["jobs"]["done"], 1)

    def test_failed_job_records_error(self) -> None:
        def failing_runner(job_dir: Path, payload: dict) -> dict:
            raise RuntimeError("boom")

        server, _ = self._start_server(failing_runner)
        job_id = self._post_job(server, {"input": "/tmp/in.mp3", "output": "/tmp/out"})["id"]
        deadline = time.time() + 10
        snapshot = {}
        while time.time() < deadline:
            snapshot = self._get(server, f"/jobs/{job_id}")
            if snapshot["state"] == "failed":
                break
            time.sleep(0.05)
        self.assertEqual(snapshot["state"], "failed")
        self.assertIn("boom", snapshot["error"])

    def test_rejects_invalid_payload(self) -> None:
        server, _ = self._start_server(lambda job_dir, payload: {})
        try:
            self._post_job(server, {"input": "/tmp/in.mp3"})
        except urllib.error.HTTPError as exc:
            self.assertEqual(exc.code, 400)
        else:
            self.fail("expected HTTP 400")

    def test_snapshot_merges_completion_fields_from_status_file(self) -> None:
        def fake_runner(job_dir: Path, payload: dict) -> dict:
            status_path = job_dir / f"{payload['job_id']}.status.json"
            status_path.write_text(
                json.dumps(
                    {
                        "progress": 1.0,
                        "phase": "done",
                        "message": "Stage 4/4: Separation finished",
                        "summary": "Done in 3.2s | mode=full | splitter=local | format=wav",
                        "running": False,
                        "finished": True,
                        "failed": False,
                    }
                ),
                encoding="utf-8",
            )
            return {"summary": {"total_seconds": 3.2}}

        server, jobs_dir = self._start_server(fake_runner)
        job_id = self._post_job(server, {"input": "/tmp/in.mp3", "output": "/tmp/out"})["id"]
        deadline = time.time() + 10
        snapshot = {}
        while time.time() < deadline:
            snapshot = self._get(server, f"/jobs/{job_id}")
            if snapshot["state"] == "done":
                break
            time.sleep(0.05)
        self.assertTrue(snapshot["finished"])
        self.assertFalse(snapshot["failed"])
        self.assertIn("Done in", snapshot["summary"])

    def test_cancel_endpoint_cancels_running_job(self) -> None:
        started = threading.Event()

        def slow_runner(job_dir: Path, payload: dict) -> dict:
            started.set()
            deadline = time.time() + 10
            while time.time() < deadline:
                if (job_dir / f"{payload['job_id']}.status.json.cancel").exists():
                    from guitar_stem_split.status import PipelineCancelledError

                    raise PipelineCancelledError()
                time.sleep(0.05)
            return {}

        server, jobs_dir = self._start_server(slow_runner)
        job_id = self._post_job(server, {"input": "/tmp/in.mp3", "output": "/tmp/out"})["id"]
        self.assertTrue(started.wait(timeout=10))

        request = urllib.request.Request(
            f"http://127.0.0.1:{server.bound_port}/jobs/{job_id}/cancel",
            data=b"{}",
            method="POST",
            headers={"Content-Type": "application/json"},
        )
        with urllib.request.urlopen(request, timeout=10) as response:
            cancel_snapshot = json.loads(response.read())
        self.assertTrue(cancel_snapshot["cancel_requested"])
        self.assertTrue((jobs_dir / f"{job_id}.status.json.cancel").exists())

        deadline = time.time() + 10
        snapshot = {}
        while time.time() < deadline:
            snapshot = self._get(server, f"/jobs/{job_id}")
            if snapshot["state"] == "cancelled":
                break
            time.sleep(0.05)
        self.assertEqual(snapshot["state"], "cancelled")
        self.assertIsNone(snapshot["error"])
        self.assertFalse((jobs_dir / f"{job_id}.status.json.cancel").exists(), "cancel marker should be cleaned up")

    def test_model_preset_resolution_applied_to_payload(self) -> None:
        from guitar_stem_split.worker import _apply_model_preset

        payload = {"model_preset": "mel-band-roformer-guitar"}
        _apply_model_preset(payload)
        self.assertEqual(payload["process_mode"], "guitar-only")
        self.assertEqual(payload["guitar_splitter"], "local")
        self.assertEqual(payload["stems_backend"], "bs-roformer")
        self.assertEqual(payload["bs_roformer_model_type"], "mel_band_roformer")


if __name__ == "__main__":
    unittest.main()
