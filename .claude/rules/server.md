---
paths:
  - "server/**"
---
# Server

- It relays and remembers. It doesn't interpret readings, change commands or decide anything the hub should.
  The exception is the van's locks and engine: `lock.ts` decides what Ram's answers mean, `ram.ts` only talks to Ram.
- **A press on the van's buttons goes to Ram once.** Never send it again, whatever comes back. "Failed" only if it certainly didn't happen.
- The hub's settings win; the server keeps a copy.
- Messages are typed in `server/src/protocol.ts`. Changing one is `/hub-message`.
- Install with `bun install`. `task server:test` and `task lint:server` (Biome and the type check) use the Node in `.nvmrc`.
- Tests run in the Workers runtime with made-up tokens, a fake Apple and a fake Ram (`RAM_HOST`). The real `RAM_…` go in Cloudflare only, never in `.dev.vars`. Keep `remoteBindings: false`.
- Log with `this.log(level, text)`: `task logs` reads it. Never a token, a whole push registration, or anything Ram said: it holds the account and the VIN.
- It must stay on Cloudflare's free plan: mind writes per message.
