#!/usr/bin/env python3
"""Check cockpit-review reviews against the brief's structure.

Usage: check_review.py review-*.md
For each file: a scores table with all seven rows and an evidence sentence each, 3-5 findings,
250-500 words per finding, and the four labelled parts. Exit 1 if any file fails.
"""
import re, sys

FACTORS = ["Aesthetics", "Practicality", "Realism", "Combat effectiveness", "Coolness", "Information", "Overall"]
PARTS = ["Observation", "Why it matters", "Fix", "Check"]

def section(text, name):
    m = re.search(rf"^##\s+{re.escape(name)}.*?$(.*?)(?=^##\s|\Z)", text, re.M | re.S)
    return m.group(1) if m else None

def check(path):
    text = open(path, encoding="utf-8").read()
    problems = []
    scores = section(text, "Scores")
    if scores is None:
        problems.append("no '## Scores' section")
    else:
        for f in FACTORS:
            m = re.search(rf"^\|\s*{re.escape(f)}[^|]*\|\s*([\d.]+)\s*\|\s*(.*?)\s*\|\s*$", scores, re.M)
            if not m: problems.append(f"score row missing or malformed: {f}")
            elif len(m.group(2).split()) < 5: problems.append(f"evidence too thin for {f}")
    findings = section(text, "Findings")
    if findings is None:
        problems.append("no '## Findings' section")
    else:
        items = re.split(r"^\d+\.\s+\*\*", findings, flags=re.M)[1:]
        if not 3 <= len(items) <= 5: problems.append(f"{len(items)} findings (want 3-5)")
        for i, it in enumerate(items, 1):
            title = it.split("**", 1)[0].strip()
            words = len(re.findall(r"\S+", it))
            if not 250 <= words <= 500: problems.append(f"finding {i} '{title}': {words} words (want 250-500)")
            for p in PARTS:
                if not re.search(rf"^\s*[-*]?\s*\**{re.escape(p)}\**\s*:", it, re.M | re.I):
                    problems.append(f"finding {i} '{title}': no '{p}:' part")
    if section(text, "Keep") is None: problems.append("no '## Keep' section")
    return problems

bad = 0
for path in sys.argv[1:]:
    probs = check(path)
    print(f"{'OK  ' if not probs else 'FAIL'} {path}")
    for p in probs: print(f"     - {p}")
    bad += bool(probs)
sys.exit(1 if bad else 0)
