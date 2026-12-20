# Web interface sources

The web interface is a single page app without runtime dependencies, so it also
works when your phone is connected to the board's own access point (no internet).

- `html_source/spa.html`: page structure (views: Play, New game, Edit, Settings)
- `html_source/spa.css`: styles
- `js_source/spa.js`: router, board rendering, polling of `/api/state`, actions

The board is the single source of truth: the page polls `GET /api/state` once a
second and renders every view from it. Actions POST to the JSON API (see the main
README) and then poll again, so several open pages always agree.

## Building

The firmware serves these files from generated headers (`html/spa.*.h`, `js/spa.js.h`),
which are not committed:

```bash
yarn install   # first time only
yarn build     # or: yarn watch
```

## Developing against a real board

Any static server that serves the three files and forwards `/api/*` to the board
works; the page itself only uses relative URLs.
