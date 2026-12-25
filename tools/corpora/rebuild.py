#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Rebuild the Chinese training inputs. Only --fetch enables network access."""
import argparse
from pathlib import Path

import dialogs
import extra as additions
import meetings
import prepare as core
import supplement


def public_profile(cache):
    # The C++ trainers require a nonempty file for every named source.
    # Leave the repository's training profile untouched.
    profile = core.ROOT / "data" / "writing" / "sources.tsv"
    rows = [row for row in core.lines(profile) if not row.startswith("tatoeba\t")]
    core.write_text(cache / "sources.tsv", "".join(rows))


def rebuild(cache, online=False, extra=(), without_tatoeba=False):
    core.prepare(cache, online, extra, without_tatoeba)
    supplement.expand(cache, online, extra)
    dialogs.build(cache, online, extra)
    meetings.generate(cache, online, extra)
    additions.generate(cache, online, extra)
    if without_tatoeba:
        public_profile(cache)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, help="Source cache and output directory")
    parser.add_argument("--fetch", action="store_true", help="Download missing, pinned public inputs")
    parser.add_argument("--without-tatoeba", action="store_true",
                        help="Exclude the 2026-12-12 Tatoeba weekly export, default to the public subdirectory")
    parser.add_argument("--exclude", type=Path, action="append", default=[],
                        help="Additional TSV targets to exclude, read from the last field")
    args = parser.parse_args()
    cache = args.cache or (core.CACHE / "public" if args.without_tatoeba else core.CACHE)
    rebuild(cache.resolve(), args.fetch, args.exclude, args.without_tatoeba)
