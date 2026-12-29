"""Sync the official TaskViewX GitHub release to its existing GitCode mirror.

Adapted from the owner's tubatools release mirror, with TaskViewX asset and
version rules. No other repository is a source or a destination.

Use normal TLS DNS, authenticated API requests without redirects, and the
official API's pre-signed PUT with no account token sent to object storage.
https://docs.gitcode.com/docs/apis/
https://docs.gitcode.com/docs/apis/get-api-v-5-repos-owner-repo-releases-tag-upload-url/
https://docs.gitcode.com/docs/apis/get-api-v-5-repos-owner-repo-releases-tag/
"""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlencode, urlsplit
from urllib.request import HTTPRedirectHandler, Request, build_opener

OWNER = "luolangaga"
GITHUB = "luolangaga/TaskViewX"
GITCODE = "https://gitcode.com/luolangaga/TaskViewX.git"
API = "https://api.gitcode.com/api/v5/repos/luolangaga/TaskViewX"
TAG_RE = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\Z")
SHA_RE = re.compile(r"[a-f0-9]{40}\Z")
DIGEST_RE = re.compile(r"(?:sha256:)?([a-f0-9]{64})\Z", re.I)
GITHUB_REMOTE = "https://github.com/luolangaga/TaskViewX.git"
MAX_INSTALLER = 512 * 1024 * 1024
MAX_SOURCE = 128 * 1024 * 1024
MAX_MANIFEST = 4096


class SyncError(RuntimeError):
    pass


class RefuseRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise SyncError(f"Unexpected HTTPS redirect (HTTP {code}); credentials not forwarded")


OPENER = build_opener(RefuseRedirect)


def require(condition, message):
    if not condition:
        raise SyncError(message)


def digest(value):
    match = DIGEST_RE.fullmatch(value or "")
    require(match is not None, "Missing or invalid SHA256 metadata")
    return match.group(1).lower()


def fingerprint(asset):
    size = asset.get("size")
    require(isinstance(size, int) and size > 0, "Missing or invalid attachment size")
    return size, digest(asset.get("digest"))


def approved_names(tag, prerelease):
    require(TAG_RE.fullmatch(tag) is not None and type(prerelease) is bool,
            "Invalid release version or prerelease indicator")
    version = tag[1:]
    installer = f"TaskViewX-{version}{'-preview' if prerelease else ''}-x64.exe"
    return {installer: MAX_INSTALLER, f"TaskViewX-{version}-source.zip": MAX_SOURCE,
            f"SHA256-{version}.txt": MAX_MANIFEST}


def gh_assets(release, tag):
    require(release.get("tag_name") == tag and release.get("draft") is False and release.get("published_at"),
            "Source release must already be published at requested tag")
    names = approved_names(tag, release.get("prerelease"))
    result = {}
    for asset in release.get("assets", []):
        name = asset.get("name", "")
        require(name in names and name not in result and asset.get("state") == "uploaded",
                "Unapproved, duplicate or unfinished release attachment")
        result[name] = fingerprint(asset)
        require(result[name][0] <= names[name], f"Attachment exceeds allowed size: {name}")
    require(set(result) == set(names), "Expected exactly the installer, source archive and SHA256 manifest")
    return result


def verify_manifest(directory, expected, tag):
    manifest = f"SHA256-{tag[1:]}.txt"
    entries = {}
    with (directory / manifest).open("r", encoding="ascii") as stream:
        for raw in stream:
            line = raw.strip()
            if not line:
                continue
            parts = line.split()
            require(len(parts) == 2 and re.fullmatch(r"[0-9a-fA-F]{64}", parts[0]),
                    "Invalid SHA256 manifest line")
            checksum, name = parts
            require(name in expected and name != manifest and name not in entries,
                    "Unexpected or duplicate name in SHA256 manifest")
            entries[name] = checksum.lower()
    require(entries == {name: fp[1] for name, fp in expected.items() if name != manifest},
            "Source checksum manifest disagrees with published GitHub asset bytes")


def remote_assets(release, expected, pending_name=None):
    result = {}
    seen = set()
    for item in release.get("assets", []):
        if item.get("type") == "source":
            continue  # GitCode-generated source archives are not uploaded files.
        name = item.get("name", "")
        require(item.get("type") == "attach" and name in expected and name not in seen,
                "GitCode contains an unapproved or duplicate attachment; no automatic deletion")
        seen.add(name)
        if name == pending_name and (not item.get("digest") or not item.get("size")):
            continue  # A just-uploaded callback may not have computed its digest yet.
        result[name] = fingerprint(item)
        require(result[name] == expected[name], f"GitCode attachment conflicts with GitHub: {name}; no overwrite")
    return result


def allowed_upload_url(url):
    p = urlsplit(url)
    host = p.hostname or ""
    return (p.scheme == "https" and p.username is None and p.password is None
            and not p.fragment and p.port in (None, 443)
            and (host in {"file.gitcode.com", "file.atomgit.com"}
                 or re.fullmatch(r"gitcode[-a-z0-9]*\.obs\.[a-z0-9-]+\.myhuaweicloud\.com", host) is not None))


def api(token, path, method="GET", payload=None, missing=False):
    require(path.startswith("/"), "Invalid API path")
    data = None if payload is None else json.dumps(payload, ensure_ascii=False).encode("utf-8")
    headers = {"Accept": "application/json", "Authorization": f"Bearer {token}"}
    if data is not None:
        headers["Content-Type"] = "application/json"
    req = Request(API + path, data=data, headers=headers, method=method)
    attempts = 3 if method == "GET" else 1
    for i in range(attempts):
        try:
            with OPENER.open(req, timeout=90) as response:
                return json.load(response)
        except HTTPError as exc:
            if missing and exc.code == 404:
                return None
            if i + 1 == attempts or exc.code not in (429, 500, 502, 503, 504):
                raise SyncError(f"GitCode API {method} failed (HTTP {exc.code})") from None
        except (URLError, TimeoutError, OSError):
            if i + 1 == attempts:
                raise SyncError(f"GitCode API {method} connection failed") from None
        time.sleep(2 ** i)


def run(*args, env=None):
    result = subprocess.run(args, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
    if result.returncode:
        detail = result.stderr.lower()
        known = next((label for pattern, label in (("atomic", "atomic push failed"), ("non-fast-forward", "remote advanced"),
                     ("authentication", "authentication failed"), ("403", "permission denied"), ("remote rejected", "remote rejected push"),
                     ("ssl", "TLS verification failed"), ("could not resolve", "DNS resolution failed"), ("connection", "connection failed"))
                     if pattern in detail), "inspect destination before retry")
        raise SyncError(f"{args[0]} operation failed (exit {result.returncode}; {known}); no automatic force or retry")
    return result.stdout.strip()


def refs(tag, remote=GITCODE):
    require(remote in (GITCODE, GITHUB_REMOTE), "Unapproved git origin")
    output = run("git", "-c", "http.followRedirects=false", "ls-remote", remote,
                 "refs/heads/main", f"refs/tags/{tag}", f"refs/tags/{tag}^{{}}")
    return {key: value for value, key in (row.split() for row in output.splitlines() if row.strip())}


def ancestor(a, b):
    return (SHA_RE.fullmatch(a or "") is not None and SHA_RE.fullmatch(b or "") is not None and
            subprocess.run(["git", "merge-base", "--is-ancestor", a, b],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0)


def plan_source_sync(remote, tag, sha, tag_object, main_sha, is_ancestor):
    main = remote.get("refs/heads/main", "")
    tag_ref = f"refs/tags/{tag}"
    require(SHA_RE.fullmatch(main or "") is not None, "GitCode main missing; refusing to create or redirect branch")
    existing = remote.get(tag_ref)
    require(existing is None or (existing == tag_object and remote.get(tag_ref + "^{}", existing) == sha),
            "GitCode tag already names a different object; refusing to replace it")
    if main != main_sha:
        if is_ancestor(main, main_sha):
            main_update = [f"{main_sha}:refs/heads/main"]
        elif is_ancestor(main_sha, main):
            main_update = []  # A newer GitCode main is never rolled back.
        else:
            raise SyncError("GitCode main diverged or is unknown locally; refusing to push")
    else:
        main_update = []
    return main_update + ([] if existing else [f"{tag_ref}:{tag_ref}"])


def sync_source(tag, sha, token, directory, main_sha, tag_object):
    tag_ref = f"refs/tags/{tag}"
    # TaskViewX already has a GitCode Pull mirror. Give it a chance to catch
    # up without a write credential, then use the owner's existing
    # non-force atomic push fallback if it is still behind.
    for attempt in range(3):
        updates = plan_source_sync(refs(tag), tag, sha, tag_object, main_sha, ancestor)
        if not updates:
            break
        if attempt < 2:
            time.sleep(10)
    if updates:
        askpass = directory / "gitcode-askpass.sh"
        askpass.write_text('#!/bin/sh\ncase "$1" in *Username*) printf "%s\\n" luolangaga;; *Password*) printf "%s\\n" "$GITCODE_ACCESS_TOKEN";; *) exit 1;; esac\n', encoding="utf-8")
        askpass.chmod(0o700)
        env = {**os.environ, "GIT_ASKPASS": str(askpass), "GIT_TERMINAL_PROMPT": "0",
               "GIT_TRACE": "0", "GIT_TRACE_CURL": "0", "GIT_CURL_VERBOSE": "0",
               "GITCODE_ACCESS_TOKEN": token}
        try:
            run("git", "-c", "credential.helper=", "-c", "http.followRedirects=false", "push",
                "--atomic", GITCODE, *updates, env=env)
        except SyncError:
            # The pull mirror may have won a race. Never force or replace refs.
            require(not plan_source_sync(refs(tag), tag, sha, tag_object, main_sha, ancestor),
                    "GitCode source is not synchronized; use the configured Pull mirror and rerun")
    after = refs(tag)
    require(after.get(tag_ref) == tag_object and after.get(tag_ref + "^{}", tag_object) == sha,
            "GitCode tag did not converge to the published source")
    require(ancestor(main_sha, after.get("refs/heads/main", "")) and ancestor(sha, main_sha),
            "GitCode main does not contain the verified GitHub main and release")
    print(f"Verified GitCode source tag {tag} = {sha}; main contains release", flush=True)


def checked_source(tag, release):
    tag_ref = f"refs/tags/{tag}"
    tag_object = run("git", "rev-parse", tag_ref)
    sha = run("git", "rev-parse", f"{tag_ref}^{{commit}}")
    main_sha = run("git", "rev-parse", "refs/remotes/origin/main")
    require(all(SHA_RE.fullmatch(value) is not None for value in (tag_object, sha, main_sha)),
            "Invalid GitHub source reference")
    remote = refs(tag, GITHUB_REMOTE)
    require(remote.get(tag_ref) == tag_object and remote.get(tag_ref + "^{}", tag_object) == sha and
            remote.get("refs/heads/main") == main_sha and ancestor(sha, main_sha),
            "GitHub tag or main changed, or release is not from main; rerun after reconciliation")
    target = release.get("target_commitish", "")
    require(not SHA_RE.fullmatch(target or "") or target == sha, "GitHub release tag/target mismatch")
    return sha, main_sha, tag_object


def status_for(release, tag):
    if release["prerelease"]:
        return "pre"
    latest = json.loads(run("gh", "api", f"repos/{GITHUB}/releases/latest"))
    require(latest.get("draft") is False and latest.get("prerelease") is False,
            "Cannot verify latest stable release")
    # Do not accidentally promote an older stable version. GitCode only
    # documents 'pre' and 'latest' as writable status values; 'none' is
    # an observed ordinary-release value. Existing historical stable
    # releases can receive idempotent metadata updates without promotion.
    return "latest" if latest.get("tag_name") == tag else "none"


def release_payload(release, tag, sha, status):
    body = release.get("body") or ""
    require(isinstance(body, str) and bool(body.strip()) and
            isinstance(release.get("name"), str) and bool(release["name"].strip()),
            "Missing published release notes or title")
    payload = {"tag_name": tag, "name": release["name"], "body": body,
               "target_commitish": sha}
    if status != "none":
        payload["release_status"] = status
    return payload


def verify_status(release, status):
    require(release.get("prerelease") is (status == "pre") and
            release.get("release_status") == status,
            "GitCode release channel differs from the GitHub release")


def get_release(token, tag):
    return api(token, "/releases/" + quote(tag, safe=""), missing=True)


def verify_target(release, tag, sha):
    require(release.get("tag_name") == tag and release.get("target_commitish") == sha,
            "GitCode release target does not match exact published commit")


def verify_file(path, expected):
    with path.open("rb") as f:
        actual = path.stat().st_size, hashlib.file_digest(f, "sha256").hexdigest()
    require(actual == expected, f"Downloaded GitHub attachment failed size/SHA256: {path.name}")


def upload_one(token, tag, path):
    info = api(token, "/releases/" + quote(tag, safe="") + "/upload_url?" + urlencode({"file_name": path.name}))
    url = info.get("url", "")
    require(allowed_upload_url(url), "GitCode response proposed an unverified upload endpoint")
    headers = info.get("headers") or {}
    require(isinstance(headers, dict) and all(isinstance(k, str) and isinstance(v, str) and
            (k.lower().startswith("x-obs-") or k.lower() in {"content-type", "content-disposition"})
            for k, v in headers.items()), "Unexpected signed upload headers; account token will not be forwarded")
    headers = {**headers, "Content-Length": str(path.stat().st_size)}
    if not any(k.lower() == "content-type" for k in headers):
        headers["Content-Type"] = "application/octet-stream"
    with path.open("rb") as stream:
        req = Request(url, data=stream, headers=headers, method="PUT")
        try:
            with OPENER.open(req, timeout=180) as response:
                require(200 <= response.status < 300, "Upload returned non-success status")
        except HTTPError as exc:
            raise SyncError(f"GitCode signed upload failed (HTTP {exc.code})") from None
        except (URLError, TimeoutError, OSError):
            raise SyncError("GitCode signed upload connection failed; check server receipt before retry") from None


def poll_attachment(token, tag, sha, expected, name):
    for attempt in range(16):
        release = get_release(token, tag)
        require(release is not None, "GitCode release disappeared during upload")
        verify_target(release, tag, sha)
        available = remote_assets(release, expected, pending_name=name)
        if name in available:
            return
        if attempt < 15:
            time.sleep(8)
    raise SyncError(f"GitCode did not confirm attachment size and SHA256: {name}")


def main():
    require(os.environ.get("GITHUB_REPOSITORY") == GITHUB, "Wrong GitHub repository")
    tag = os.environ.get("RELEASE_TAG", "")
    token = os.environ.get("GITCODE_ACCESS_TOKEN", "")
    require(TAG_RE.fullmatch(tag) is not None, "Invalid release tag (expected vMAJOR.MINOR.PATCH)")
    require(bool(token.strip()), "Missing TaskViewX Actions secret GITCODE_ACCESS_TOKEN")
    github_repo = json.loads(run("gh", "api", f"repos/{GITHUB}"))
    require(github_repo.get("full_name") == GITHUB and github_repo.get("private") is False and
            github_repo.get("default_branch") == "main", "GitHub source must be the approved public TaskViewX repository")
    release = json.loads(run("gh", "api", f"repos/{GITHUB}/releases/tags/{tag}"))
    expected = gh_assets(release, tag)
    status = status_for(release, tag)
    sha, main_sha, tag_object = checked_source(tag, release)
    payload = release_payload(release, tag, sha, status)
    prior = get_release(token, tag)
    if prior is not None:
        verify_target(prior, tag, sha)
        remote_assets(prior, expected)
    if status == "none":
        require(prior is not None and prior.get("release_status") == "none" and
                prior.get("prerelease") is False,
                "Historical stable release is not already ordinary on GitCode; refusing to promote or change latest")
    with tempfile.TemporaryDirectory(prefix="gitcode-release-") as tmp:
        directory = Path(tmp)
        # Download and validate the *complete* GitHub release, including its
        # checksum manifest, prior to any write. Matching remote files are
        # skipped only during uploads.
        for name, fingerprint_ in expected.items():
            run("gh", "release", "download", tag, "--repo", GITHUB, "--pattern", name, "--dir", tmp)
            verify_file(directory / name, fingerprint_)
            print(f"Verified GitHub size and SHA256: {name}", flush=True)
        verify_manifest(directory, expected, tag)
        # Detect replacement of release assets, notes or tags during downloads.
        newer = json.loads(run("gh", "api", f"repos/{GITHUB}/releases/tags/{tag}"))
        require(gh_assets(newer, tag) == expected and
                newer.get("prerelease") is release["prerelease"] and newer.get("id") == release.get("id") and
                newer.get("name") == release.get("name") and newer.get("body") == release.get("body") and
                status_for(newer, tag) == status and checked_source(tag, newer) == (sha, main_sha, tag_object),
                "Source release changed during verification; rerun without publishing mismatched files")
        sync_source(tag, sha, token, directory, main_sha, tag_object)
        current = get_release(token, tag)
        if current is None:
            require(status != "none", "Historical ordinary stable release disappeared; refusing to create")
            # GitCode's documented API does not provide draft releases.
            # Keep the status and clearly label incomplete uploads. A
            # restarted sync resumes matching files and removes this notice.
            pending = {**payload, "body": "**Attachment sync in progress. Use the GitHub release until verified.**\n\n" + payload["body"]}
            current = api(token, "/releases", "POST", pending)
            verify_status(current, status)
        verify_target(current, tag, sha)
        available = remote_assets(current, expected)
        # Upload the checksum manifest and source first, installer last so
        # updaters cannot discover an installer before its checksum is present.
        for name in sorted(expected, key=lambda n: (n.endswith(".exe"), not n.endswith(".txt"), n)):
            if name in available:
                print(f"Already verified (skip): {name}", flush=True)
                continue
            path = directory / name
            require(path.is_file(), "A verified source attachment disappeared; rerun safely")
            upload_error = None
            try:
                upload_one(token, tag, path)
            except SyncError as exc:
                upload_error = exc
            try:
                poll_attachment(token, tag, sha, expected, name)
            except SyncError:
                if upload_error is not None:
                    raise upload_error from None
                raise
            print(f"Verified uploaded GitCode size and SHA256: {name}", flush=True)
        final = get_release(token, tag)
        require(final is not None, "GitCode release disappeared")
        verify_target(final, tag, sha)
        require(remote_assets(final, expected) == expected, "Incomplete GitCode attachment inventory")
        update = {k: payload[k] for k in ("name", "body", "release_status") if k in payload}
        # A historical stable release never changes the latest designation.
        if status == "none":
            verify_status(final, status)
        if any(final.get(k) != v for k, v in update.items()) or final.get("prerelease") is not release["prerelease"]:
            api(token, "/releases/" + quote(tag, safe=""), "PATCH", update)
        final = get_release(token, tag)
        require(final is not None, "GitCode release disappeared after final update")
        verify_target(final, tag, sha)
        verify_status(final, status)
        require(remote_assets(final, expected) == expected, "Incomplete GitCode attachment inventory")
        require(all(final.get(k) == v for k, v in update.items()), "GitCode release metadata verification failed")
    print(f"Verified complete GitCode release {tag}: {len(expected)} matching attachments, title/body/status and exact source {sha}", flush=True)


if __name__ == "__main__":
    try:
        main()
    except SyncError as exc:
        print(f"::error::{exc}", file=sys.stderr)
        sys.exit(1)
    except Exception as exc:
        # Never log exception URLs, server bodies, signed credentials or headers.
        print(f"::error::Synchronization failed ({type(exc).__name__}); inspect public release before retrying", file=sys.stderr)
        sys.exit(1)
