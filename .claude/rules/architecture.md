---
paths:
  - "firmware/**"
  - "fan-board/**"
  - "server/**"
  - "Juno/**"
  - "JunoKit/**"
  - "PhoneWidgets/**"
  - "Watch/**"
  - "WatchWidgets/**"
  - "Shared/**"
---
# Architecture

`docs/ARCHITECTURE.md` is the system design. A change fits it, or changes it with the owner's yes.

- **Do `/architecture` first** when a change adds or moves any of these: a part, a device, a kind of data or where it's kept, a command or
  its path, a connection, a task or background job, a key, a cloud service. Or when a decision moves from one part to another.
- **One owner for each piece of data.** A copy is for showing, never for deciding.
- **Don't copy what's under "Where it isn't even"** in that doc: those are known exceptions, not examples.
- `task lint:rules` holds the boundaries a script can see. When it stops you, the design is what to look at. Adding a file to a rule's
  exceptions is changing the design: ask.
