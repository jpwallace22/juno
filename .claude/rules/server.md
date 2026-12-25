---
paths:
  - "server/**"
---
# Server

- It relays and remembers. It doesn't interpret readings, change commands or decide anything the hub should.
- The hub's settings win; the server keeps a copy.
- Messages are typed in `server/src/protocol.ts`. Changing one is `/hub-message`.
- Install with `bun install`. `task server:test` and `task lint:server` (Biome and the type check) use the Node in `.nvmrc`.
- Tests run in the Workers runtime with made-up tokens and a fake Apple. Keep `remoteBindings: false`.
- Log with `this.log(level, text)`: `task logs` reads it. Never a token or a whole push registration.
- It must stay on Cloudflare's free plan: mind writes per message.
