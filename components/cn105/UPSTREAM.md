# MitsubishiCN105ESPHome portable CN105 package

The six package files are unchanged copies of
[MitsubishiCN105ESPHome commit 85854d0](https://github.com/MitsubishiCN105ESPHome/MitsubishiCN105ESPHome/tree/85854d07230513aae82f33bbbdc1443f7f0865d8/components/cn105),
the merge of PR #801. The BSD 2-Clause license credits Eric Chavet,
MitsubishiCN105ESPHome contributors and Geoff Davis; upstream also credits
SwiCago's original CN105 research and HeatPump library.

This package is vendored at a single revision so host and ESP-IDF builds
remain reproducible without fetching protocol sources. Host builds link
the upstream `cn105_protocol` interface target; ESP-IDF discovers `cn105`
as a local component. Matter-specific framing, session, UART and application
adapters remain in this project.

To update, copy only the six files listed in the upstream component's
`idf_component.yml` from one reviewed commit, including its license. Update
this revision, then run host CTest and the firmware board checks. Do not
copy the ESPHome-specific driver or replace the local session before the
upstream extraction is complete (issue #800).
