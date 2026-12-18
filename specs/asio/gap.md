---
type: "Spec Gap"
title: "ASIO Driver Gaps"
description: "Active implementation and evidence gaps for dxcaasio.dll."
tags: [specs, asio, gap]
---

# ASIO Driver Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| Commercial DAW/rhythm ASIO hosts & live input | `R-ASIO-1.1`–`2.3` | partial | `dxca-asio-core-spec` (incl. panel validation) and Wine `harness-asio-x86` (`buf=256`, `switches=406`, `rt_underruns=0`, `AUHAL p99=18.875us`) verified; commercial DAW/rhythm hosts, live mic input, and visual dialog qualification under DAWs pending. |
