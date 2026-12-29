"""Offline fixtures exercising the actual synchronization entry point.

No external requests, no real account data, and no access to Secrets.
"""
import hashlib
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import sync_gitcode_release as s

TAG = "v0.12.1"
RELEASE_SHA = "a" * 40
MAIN = "b" * 40
OLD = "c" * 40
NEW = "d" * 40
INSTALLER = "TaskViewX-0.12.1-preview-x64.exe"
SOURCE = "TaskViewX-0.12.1-source.zip"
MANIFEST = "SHA256-0.12.1.txt"
FILES = {INSTALLER: b"test-installer-only", SOURCE: b"test-source-only"}
FILES[MANIFEST] = b"".join(
    hashlib.sha256(data).hexdigest().encode() + b"  " + name.encode() + b"\n"
    for name, data in FILES.items())
EXPECTED = {name: (len(data), hashlib.sha256(data).hexdigest()) for name, data in FILES.items()}
RELEASE = {
    "id": 1234, "name": "TaskViewX 0.12.1 Preview", "body": "# Test release notes",
    "tag_name": TAG, "target_commitish": RELEASE_SHA, "draft": False, "prerelease": True,
    "published_at": "2026-01-01T00:00:00Z",
    "assets": [{"name": name, "state": "uploaded", "size": fp[0], "digest": "sha256:" + fp[1]}
               for name, fp in EXPECTED.items()]
}
ENV = {"GITHUB_REPOSITORY": s.GITHUB, "RELEASE_TAG": TAG, "GITCODE_ACCESS_TOKEN": "fixture-only"}
REPO = {"full_name": s.GITHUB, "private": False, "default_branch": "main"}
SOURCE_TUPLE = (RELEASE_SHA, MAIN, RELEASE_SHA)


def asset(name):
    size, digest = EXPECTED[name]
    return {"name": name, "type": "attach", "size": size, "digest": digest}


def mirrored(*names):
    return {**s.release_payload(RELEASE, TAG, RELEASE_SHA, "pre"),
            "prerelease": True,
            "assets": [{"name": "automatic-source.zip", "type": "source"}, *(asset(n) for n in names)]}


class Policy(unittest.TestCase):
    def test_approved_preview_and_stable_names(self):
        self.assertEqual(set(s.approved_names(TAG, True)), set(FILES))
        self.assertEqual(set(s.approved_names(TAG, False)),
                         {"TaskViewX-0.12.1-x64.exe", SOURCE, MANIFEST})
        self.assertEqual(s.gh_assets(RELEASE, TAG), EXPECTED)

    def test_bad_release_and_attachments(self):
        variants = [
            {**RELEASE, "draft": True},
            {**RELEASE, "published_at": None},
            {**RELEASE, "prerelease": False},
            {**RELEASE, "assets": RELEASE["assets"][:-1]},
            {**RELEASE, "assets": RELEASE["assets"] + [RELEASE["assets"][0]]},
            {**RELEASE, "assets": [{**RELEASE["assets"][0], "name": "../secret.txt"}, *RELEASE["assets"][1:]]},
            {**RELEASE, "assets": [{**RELEASE["assets"][0], "digest": None}, *RELEASE["assets"][1:]]},
            {**RELEASE, "assets": [{**RELEASE["assets"][0], "size": s.MAX_INSTALLER + 1}, *RELEASE["assets"][1:]]},
        ]
        for release in variants:
            with self.subTest(release=release), self.assertRaises(s.SyncError):
                s.gh_assets(release, TAG)

    def test_manifest(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            (directory / MANIFEST).write_bytes(FILES[MANIFEST])
            s.verify_manifest(directory, EXPECTED, TAG)
            for content in (b"", b"garbage", FILES[MANIFEST] + FILES[MANIFEST],
                            FILES[MANIFEST].replace(b"test-source-only", b"bad") + b"0" * 64 + b"  private.txt"):
                (directory / MANIFEST).write_bytes(content)
                with self.assertRaises(s.SyncError):
                    s.verify_manifest(directory, EXPECTED, TAG)

    def test_remote_conflicts_never_overwritten(self):
        self.assertEqual(s.remote_assets(mirrored(SOURCE), EXPECTED), {SOURCE: EXPECTED[SOURCE]})
        for bad in ({**asset(INSTALLER), "size": 1}, {**asset(INSTALLER), "digest": "0" * 64},
                    {**asset(INSTALLER), "name": "another-release.exe"}, asset(SOURCE)):
            r = mirrored(SOURCE)
            r["assets"].append(bad)
            with self.assertRaises(s.SyncError):
                s.remote_assets(r, EXPECTED)

    @staticmethod
    def lineage(a, b):
        chain = (OLD, RELEASE_SHA, MAIN, NEW)
        return a in chain and b in chain and chain.index(a) <= chain.index(b)

    def test_source_fast_forward_and_exact_tag(self):
        plan = lambda refs: s.plan_source_sync(refs, TAG, RELEASE_SHA, RELEASE_SHA, MAIN, self.lineage)
        ref = "refs/tags/" + TAG
        self.assertEqual(plan({"refs/heads/main": OLD}), [MAIN + ":refs/heads/main", ref + ":" + ref])
        self.assertFalse(plan({"refs/heads/main": MAIN, ref: RELEASE_SHA}))
        self.assertFalse(plan({"refs/heads/main": NEW, ref: RELEASE_SHA}))
        self.assertEqual(plan({"refs/heads/main": NEW}), [ref + ":" + ref])
        for r in ({"refs/heads/main": "", ref: RELEASE_SHA}, {"refs/heads/main": MAIN, ref: OLD},
                  {"refs/heads/main": "e" * 40}, {"refs/heads/main": MAIN, ref: RELEASE_SHA, ref + "^{}": OLD}):
            with self.assertRaises(s.SyncError):
                plan(r)

    def test_signed_upload_hosts(self):
        for url in ("https://file.gitcode.com/upload?Signature=test", "https://file.atomgit.com/upload",
                    "https://gitcode-attach.obs.cn-south-1.myhuaweicloud.com/upload"):
            self.assertTrue(s.allowed_upload_url(url))
        for url in ("http://file.gitcode.com/upload", "https://file.gitcode.com.evil.invalid/upload",
                    "https://evil.invalid/upload", "https://bad@file.gitcode.com/upload",
                    "https://file.gitcode.com:81/upload", "https://file.gitcode.com/upload#frag"):
            self.assertFalse(s.allowed_upload_url(url))

    def test_channel_and_notes(self):
        p = s.release_payload(RELEASE, TAG, RELEASE_SHA, s.status_for(RELEASE, TAG))
        self.assertEqual(p["release_status"], "pre")
        self.assertEqual(p["name"], RELEASE["name"])
        self.assertEqual(p["body"], RELEASE["body"])
        s.verify_status(mirrored(), "pre")
        with self.assertRaises(s.SyncError):
            s.verify_status({**mirrored(), "prerelease": False}, "pre")
        stable = {**RELEASE, "prerelease": False}
        with patch.object(s, "run", return_value=json.dumps(stable)):
            self.assertEqual(s.status_for(stable, TAG), "latest")
        with patch.object(s, "run", return_value=json.dumps({**stable, "tag_name": "v0.13.0"})):
            self.assertEqual(s.status_for(stable, TAG), "none")
            self.assertNotIn("release_status", s.release_payload(stable, TAG, RELEASE_SHA, "none"))

    def test_bad_tag_and_missing_credential_fail_before_network(self):
        for overrides in ({"GITCODE_ACCESS_TOKEN": ""}, {"RELEASE_TAG": "v0.12.1/../../"},
                          {"GITHUB_REPOSITORY": "other/repo"}):
            with patch.dict(os.environ, {**ENV, **overrides}, clear=True), patch.object(s, "run") as run, \
                 patch.object(s, "api") as api:
                with self.assertRaises(s.SyncError):
                    s.main()
                run.assert_not_called()
                api.assert_not_called()


class EntryPoint(unittest.TestCase):
    def execute(self, state=None, corrupt=False, corrupt_manifest=False, changed=False, existing_conflict=False):
        calls = []
        release_reads = 0
        source = dict(RELEASE)
        expected = dict(EXPECTED)
        files = dict(FILES)
        if corrupt_manifest:
            # GitHub digest is internally valid, but its published manifest disagrees.
            files[MANIFEST] = b"0" * 64 + b"  " + SOURCE.encode() + b"\n"
            expected[MANIFEST] = (len(files[MANIFEST]), hashlib.sha256(files[MANIFEST]).hexdigest())
            source["assets"] = [{**a, "size": expected[a["name"]][0], "digest": expected[a["name"]][1]}
                                for a in RELEASE["assets"]]

        def command(*args, env=None):
            nonlocal release_reads
            if args == ("gh", "api", "repos/" + s.GITHUB):
                return json.dumps(REPO)
            if args == ("gh", "api", f"repos/{s.GITHUB}/releases/tags/{TAG}"):
                release_reads += 1
                return json.dumps({**source, "body": "changed"} if changed and release_reads > 1 else source)
            if args[:3] == ("gh", "release", "download"):
                name = args[args.index("--pattern") + 1]
                directory = Path(args[args.index("--dir") + 1])
                (directory / name).write_bytes(b"corrupt" if corrupt and name == INSTALLER else files[name])
                calls.append(("download", name))
                return ""
            self.fail("Unexpected subprocess")

        def api(token, path, method="GET", payload=None, missing=False):
            nonlocal state
            if method == "POST":
                self.assertIsNone(state)
                self.assertIn("in progress", payload["body"])
                state = {**payload, "prerelease": payload["release_status"] == "pre", "assets": []}
            elif method == "PATCH":
                self.assertEqual(payload["body"], RELEASE["body"])
                state.update(payload)
            else:
                self.fail("Unexpected API mutation")
            calls.append((method, path))
            return state

        def upload(token, tag, path):
            self.assertEqual(path.read_bytes(), files[path.name])
            calls.append(("upload", path.name))
            state["assets"].append(asset(path.name))

        with patch.dict(os.environ, ENV, clear=True), patch.object(s, "run", side_effect=command), \
             patch.object(s, "checked_source", return_value=SOURCE_TUPLE), \
             patch.object(s, "get_release", side_effect=lambda *_: state), \
             patch.object(s, "sync_source", side_effect=lambda *args: calls.append(("source", RELEASE_SHA))), \
             patch.object(s, "upload_one", side_effect=upload), patch.object(s, "api", side_effect=api):
            if corrupt or corrupt_manifest or changed or existing_conflict:
                with self.assertRaises(s.SyncError):
                    s.main()
                self.assertTrue(all(op == "download" for op, _ in calls))
            else:
                s.main()
        return state, calls

    def test_create_then_rerun_is_idempotent(self):
        state, calls = self.execute()
        uploads = [name for op, name in calls if op == "upload"]
        self.assertEqual(set(uploads), set(FILES))
        self.assertEqual(uploads[-1], INSTALLER)
        self.assertEqual(s.remote_assets(state, EXPECTED), EXPECTED)
        self.assertEqual(state["body"], RELEASE["body"])
        self.assertEqual(calls[-1][0], "PATCH")
        state2, second = self.execute(state)
        self.assertEqual(s.remote_assets(state2, EXPECTED), EXPECTED)
        self.assertFalse(any(op in ("POST", "PATCH", "upload") for op, _ in second))

    def test_resume_only_missing_file(self):
        state, calls = self.execute(mirrored(MANIFEST, SOURCE))
        self.assertEqual([name for op, name in calls if op == "upload"], [INSTALLER])
        self.assertEqual(s.remote_assets(state, EXPECTED), EXPECTED)

    def test_bad_source_bytes_no_mutation(self):
        self.execute(corrupt=True)

    def test_manifest_disagreement_no_mutation(self):
        self.execute(corrupt_manifest=True)

    def test_concurrent_source_edit_no_mutation(self):
        self.execute(changed=True)

    def test_existing_remote_conflict_no_mutation(self):
        wrong = mirrored(SOURCE)
        wrong["assets"][1]["digest"] = "0" * 64
        self.execute(wrong, existing_conflict=True)


if __name__ == "__main__":
    unittest.main()
