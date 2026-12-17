---
type: "Spec Gap"
title: "Deployment Gaps"
description: "Active implementation and evidence gaps for dxca packaging and Wine staging."
tags: [specs, deploy, gap]
---

# Deployment Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Live Rosetta/ARM64EC Wine runtime execution | `R-DEPLOY-1.1`–`3.2` | partial | All 6 build configurations (`arm64`/`x86_64` unixlib, `i386`/`x86_64`/`arm64ec`/`aarch64` PE), `install_name` audits, `package_release.py`, `packaging/install.sh`, and `dxca-test-packaging` coexistence test implemented; live 64-bit/ARM64EC Wine title runs pending. |
