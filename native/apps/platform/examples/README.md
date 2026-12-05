# Manifest examples

These are metadata fixtures for the planned version 1 contract. They contain no application executable or artwork and cannot be installed as complete bundles.

- `organizer/manifest.json`: ordinary shell command, no SDK registration.
- `python-service/manifest.json`: headless Python service, no display or heartbeat requirement; installing it does not enable automatic startup.
- `sdl-ui/manifest.json`: graphical C++ application using the future MinPocket SDL2 backend and optional tray/events integration.

Each manifest must validate against `../manifest.schema.json`. File existence, ZIP extraction, interpreter availability, dependency resolution, and device integration require separate installer/runtime validation.
