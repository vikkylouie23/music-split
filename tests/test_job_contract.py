from __future__ import annotations

import json
import os
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest.mock import patch
from urllib.error import HTTPError
from urllib.request import Request, urlopen

import soundfile as sf
import numpy as np

from guitar_stem_split.cli import main
from guitar_stem_split.config import AppConfig, DEFAULT_STEMS, RuntimeOptions
from guitar_stem_split.history import append_history_entry, history_file, state_dir, upsert_workspace_state
from guitar_stem_split.jobs import build_config, execute_job
from guitar_stem_split.model_pool import ModelPool
from guitar_stem_split.models import BandSplitSeparator, BSRoformerStage, MvsepLeadRhythmClient
from guitar_stem_split.models.stem_separator import StemSeparationResult
from guitar_stem_split.one_click import resolve_preset
from guitar_stem_split.status import PipelineCancelledError, StatusReporter
from guitar_stem_split.worker import PipelineServer, run_job_with_pool


class JobContractTests(unittest.TestCase):
    """Use real file I/O and the public worker/CLI with inexpensive model doubles."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name).resolve()
        self.source = self.home / "mix.wav"
        self.output = self.home / "output"
        self.output.mkdir()
        self.output.joinpath("guitar_stem_split.log").write_text("Launching\n")
        self.status = self.home / "job.json"
        self.pool = ModelPool()
        self.samples = np.ones((2048, 2), dtype=np.float32) * 0.01
        sf.write(self.source, self.samples, 44100)

        self.start_patch(patch.dict(os.environ, HOME=str(self.home), MVSEP_API_TOKEN="", GSS_DAEMON_TOKEN=""))
        def isolated_config(payload):
            config = build_config(payload)
            config.model.bandsplit_checkpoint = self.home / "missing.ckpt"
            return config

        self.start_patch(patch("guitar_stem_split.jobs.build_config", side_effect=isolated_config))
        self.start_patch(patch("guitar_stem_split.pipeline.estimate_track_metadata", return_value={"key": "", "bpm": ""}))
        self.separator = self.start_patch(patch("guitar_stem_split.pipeline.create_stem_separator"))
        self.separator.return_value.separate.side_effect = self.render
        self.start_patch(patch.object(BandSplitSeparator, "separate", side_effect=self.render_guitar))
        self.upload = self.start_patch(patch.object(MvsepLeadRhythmClient, "separate", side_effect=TimeoutError()))

    def start_patch(self, patcher):
        self.addCleanup(patcher.stop)
        return patcher.start()

    def render(self, source, folder):
        folder.mkdir()
        stems = {name: folder / f"{name}.wav" for name in DEFAULT_STEMS}
        for path in stems.values():
            sf.write(path, self.samples, 44100)
        return StemSeparationResult(stems, stems.copy())

    def render_guitar(self, source, folder, stem_prefix):
        folder.mkdir()
        paths = {name: folder / f"{name}.wav" for name in ("lead_guitar", "rhythm_guitar")}
        for path in paths.values():
            sf.write(path, self.samples, 44100)
        return paths

    def payload(self, job_id, **extras):
        return dict(job_id=job_id, input=str(self.source), output=str(self.output),
                    device="cpu", output_format="wav", **extras)

    def test_cli_then_daemon_preserve_existing_stems_and_history(self):
        args = ["separate", "--job-id", "first", "--input", str(self.source), "--output", str(self.output),
                "--status-file", str(self.status), "--output-format", "wav", "--device", "cpu"]
        with patch("builtins.print"):
            self.assertEqual(main(args), 0)
        first = json.loads(self.status.read_text())
        self.assertEqual(first["provider"], "none")
        self.assertEqual(first["job_id"], "first")
        sentinel = self.output / "stems" / "unrelated.txt"
        sentinel.write_text("mine")
        original = {p: p.read_bytes() for p in self.output.rglob("*") if p.is_file() and p.suffix != ".log"}

        result = run_job_with_pool(self.pool, self.home, self.payload(
            "next", model_preset="mel-band-roformer-guitar", write_manifest=False,
        ))
        config = self.separator.call_args.args[0].model
        self.assertEqual(config.bs_roformer_checkpoint, config.mel_band_roformer_guitar_checkpoint)
        self.assertEqual(config.bs_roformer_config_path, config.mel_band_roformer_guitar_config_path)
        self.assertEqual(result["stems"], {})
        self.assertEqual(len(result["guitar_detail"]), 2)
        self.assertEqual(result["guitar_split"]["provider"], "local-feature")
        self.assertEqual({p: p.read_bytes() for p in original}, original)
        self.assertTrue(self.output.joinpath("guitar_stem_split.log").read_text().startswith("Launching"))
        self.assertFalse((Path(result["output_dir"]) / "manifest.json").exists())
        manifest_path = state_dir() / "results" / "next" / "manifest.json"
        self.assertEqual(json.loads(manifest_path.read_text()), result)
        entries = json.loads(history_file().read_text())
        self.assertEqual([row["id"] for row in entries], ["next", "first"])
        self.assertEqual([row["export_count"] for row in entries], [2, 6])
        self.assertEqual(entries[0]["manifest_file"], str(manifest_path))
        self.assertEqual(entries[0]["input_md5"], entries[1]["input_md5"])
        self.assertTrue(all(Path(record["path"]).is_file() for row in entries for record in row["export_records"]))
        self.assertNotIn(".separating-", history_file().read_text())

    def test_failure_and_cancel_never_expose_partial_results(self):
        def partial(*args):
            self.render(*args)
            raise PipelineCancelledError

        self.separator.return_value.separate.side_effect = partial
        with self.assertRaises(PipelineCancelledError):
            execute_job(self.payload("stop"), status_file=self.status, log_file=None)
        self.assertEqual(json.loads(self.status.read_text())["phase"], "cancelled")
        self.assertFalse(history_file().exists())
        self.assertEqual([p.name for p in self.output.iterdir()], ["guitar_stem_split.log"])

    def test_cancel_reaps_running_roformer_subprocess(self):
        stage = BSRoformerStage(AppConfig(), RuntimeOptions(), StatusReporter(self.status))
        stage.config.model.bs_roformer_timeout_seconds = 5
        marker = self.status.with_name(self.status.name + ".cancel")
        command = [sys.executable, "-c", "import pathlib,sys,time; pathlib.Path(sys.argv[1]).touch(); time.sleep(20)",
                   str(marker)]
        with self.assertRaises(PipelineCancelledError):
            stage._run_external_inference(command, self.home)
        self.assertTrue(marker.exists())

    def test_cancel_during_cloud_split_never_reports_partial_success(self):
        self.upload.side_effect = PipelineCancelledError
        payload = self.payload("stopcloud", process_mode="full", guitar_splitter="mvsep", mvsep_api_token="example")
        with self.assertRaises(PipelineCancelledError):
            execute_job(payload, status_file=self.status, log_file=None)
        self.assertFalse(history_file().exists())
        self.assertFalse((self.output / "stems").exists())
        self.assertEqual(json.loads(self.status.read_text())["phase"], "cancelled")

    def test_history_write_failure_returns_saved_result_with_warning(self):
        history_file().parent.mkdir(parents=True)
        history_file().write_text("unreadable")
        result = execute_job(self.payload("saved"), status_file=self.status, log_file=None)
        self.assertEqual(history_file().read_text(), "unreadable")
        status = json.loads(self.status.read_text())
        self.assertIn("history", status["warning"])
        self.assertFalse(status["failed"])
        self.assertEqual(result, json.loads(Path(status["manifest_file"]).read_text()))

    def test_auxiliary_paths_cannot_corrupt_source(self):
        before = self.source.read_bytes()
        with self.assertRaises(ValueError):
            execute_job(self.payload("alias"), status_file=self.source, log_file=None)
        self.status.symlink_to(self.source)
        with self.assertRaises(ValueError):
            execute_job(self.payload("alias"), status_file=None, log_file=self.status)
        self.assertEqual(before, self.source.read_bytes())

    def test_auto_cannot_upload_even_with_credentials(self):
        result = execute_job(self.payload("offline", process_mode="full", guitar_splitter="auto",
                                          mvsep_api_token="private-value"), status_file=self.status, log_file=None)
        self.upload.assert_not_called()
        self.assertEqual(result["guitar_split"]["provider"], "local-feature")
        self.assertNotIn("private-value", history_file().read_text())

    def test_cloud_missing_credentials_preflight_then_keep_local_stems_on_timeout(self):
        payload = self.payload("nocreds", process_mode="full", guitar_splitter="mvsep")
        with self.assertRaisesRegex(RuntimeError, "token not found"):
            execute_job(payload, status_file=self.status, log_file=None)
        self.separator.assert_not_called()
        payload.update(job_id="timeout", mvsep_api_token="private-value")
        result = execute_job(payload, status_file=self.status, log_file=None)
        self.upload.assert_called_once()
        self.assertEqual(len(result["stems"]), 6)
        self.assertFalse(result["guitar_detail"])
        self.assertEqual(result["guitar_split"]["provider"], "none")
        self.assertIn("MVSep", json.loads(self.status.read_text())["warning"])
        self.assertNotIn("private-value", history_file().read_text())

    def test_bandsplit_reuses_weights_but_not_job_options_or_reporters(self):
        config = AppConfig()
        config.model.bandsplit_checkpoint = self.home / "no.ckpt"
        one = StatusReporter(self.home / "first.json")
        two = StatusReporter(self.home / "second.json")
        a = self.pool.get_bandsplit_separator(config, resolve_preset("balanced"), one, "cpu", "wav", 192)
        b = self.pool.get_bandsplit_separator(config, resolve_preset("faster"), two, "cpu", "flac", 320)
        self.assertIs(a.window, b.window)
        self.assertIs(a.reporter, one)
        self.assertIs(b.reporter, two)
        self.assertEqual((a.preset.name, b.preset.name), ("balanced", "faster"))
        self.assertEqual((a.output_format, b.output_format), ("wav", "flac"))
        self.assertEqual(self.pool.load_count, 1)

    def test_history_retains_tracks_and_rejects_late_snapshots(self):
        path = history_file()
        path.parent.mkdir(parents=True)
        entries = [{"id": str(i), "input_md5": "same"} for i in range(40)]
        path.write_text(json.dumps(entries))
        append_history_entry({"id": "same"})
        latest = {"revision": 3, "loop": [], "volumes": {}}
        upsert_workspace_state("same", latest)
        upsert_workspace_state("same", {"revision": 2, "loop": [1, 2]})
        current = json.loads(path.read_text())
        self.assertEqual(len(current), 41)
        self.assertEqual(current[0]["workspace"], latest)
        self.assertNotIn("workspace", current[1])
        path.write_text("broken json")
        with self.assertRaises(ValueError):
            append_history_entry({"id": "new"})
        self.assertEqual(path.read_text(), "broken json")

    def test_daemon_requires_token_and_duplicate_post_does_not_rerun(self):
        with patch.dict(os.environ, GSS_DAEMON_TOKEN="secret"):
            server = PipelineServer("127.0.0.1", 0, self.home / "jobs")
        server.start()
        self.addCleanup(server.shutdown)

        def request(path, payload=None, token="secret"):
            data = None if payload is None else json.dumps(payload).encode()
            req = Request(f"http://127.0.0.1:{server.bound_port}{path}", data=data, headers={"X-GSS-Token": token})
            with urlopen(req, timeout=3) as response:
                return json.load(response)

        payload = self.payload("http", write_manifest=False)
        for path, body in [("/health", None), ("/jobs", payload), ("/jobs/http", None), ("/jobs/http/cancel", {})]:
            with self.assertRaises(HTTPError) as error:
                request(path, body, "invalid")
            self.assertEqual(error.exception.code, 401)
        for invalid in ({"job_id": "../x"}, {"output_format": "invalid"}, {"bs_roformer_repo": "custom"}):
            with self.assertRaises(HTTPError) as error:
                request("/jobs", {**payload, **invalid})
            self.assertEqual(error.exception.code, 400)

        self.assertEqual(request("/jobs", payload)["id"], "http")
        self.assertEqual(request("/jobs", payload)["id"], "http")
        with self.assertRaises(HTTPError) as error:
            request("/jobs", {**payload, "output_format": "flac"})
        self.assertEqual(error.exception.code, 409)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            status = request("/jobs/http")
            if status["finished"]:
                break
            time.sleep(0.02)
        self.assertEqual(status["state"], "done")
        self.assertEqual(status["job_id"], "http")
        self.assertEqual(status["provider"], "none")
        self.assertEqual(status["output_dir"], str(self.output))
        self.assertTrue(Path(status["log_file"]).is_file())
        self.assertEqual(status["manifest_file"], json.loads(history_file().read_text())[0]["manifest_file"])
        self.separator.assert_called_once()


if __name__ == "__main__":
    unittest.main()
