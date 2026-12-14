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
| Builtin & app-local cross targets | `R-DEPLOY-1.1`, `R-DEPLOY-2.1` | not started | Wine builtin/app-local Meson targets and staging helper scripts not yet added. |
| `install_name` & graphics coexistence | `R-DEPLOY-3.1`–`3.2` | not started | `otool -L` `install_name` audit and `dxmt9` coexistence test missing. |
