---
type: "Spec Gap"
title: "Tests Gaps"
description: "Active implementation and evidence gaps for dxca testing."
tags: [specs, tests, gap]
---

# Tests Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Wild full-scene completion & live mic checks | `R-TEST-2.2`, `R-TEST-3.1`–`3.2` | partial | 7/7 `dsound` conformance, 9 Ephyra PBTs/hunters, `dxca-frontends-prop-spec`, 4 `hunt_temporal` runtime targets, and all 7 Wine harnesses (`midi-winmm`, `wasapi-mmcss`, `xaudio2-scene`, `dsound-fx`, `openal-ext`, `asio`, `midi-in`) pass; headless SFIV blocked on `dxmt9-wsi`, GUI wild titles & live mic remain. |
