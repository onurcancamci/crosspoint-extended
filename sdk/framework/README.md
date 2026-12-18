# SDK framework components and font cuts

`sdk_sources.json` lists every optional SDK framework source and font cut that
`scripts/build_app.py` may compile into an app. Components are selected by
scanning the app's undefined symbols: the build compiles only sources that
provide a referenced symbol (and repeats transitively), so an app never links
an all-components/all-fonts registry object. Each build writes
`<output>.sdk.json` with the exact framework sources and font cuts used.
