---
name: architecture
description: Fit a change to Juno's system design. Use before proposing, planning or coding anything that adds or moves a part, device, kind of data, storage, command path, connection, protocol, background task, key or cloud service, or that moves a decision between the hub, server and apps. Also for reviewing a plan or diff against the design.
---
# Fit it to the architecture

## 1. Read the design

All of `docs/ARCHITECTURE.md`, then the section it links to for the part you're changing. If `docs/internal` has a design for this area,
read that too: it says what's planned, and `docs/ARCHITECTURE.md` says what's there.

## 2. Answer these

| Question | A wrong answer looks like |
|---|---|
| Which part owns it? | Two parts can both change it, or an app works it out |
| Where is it kept, and for how long? | Nobody said what a restart, a power cut or a month offline does to it |
| How does it travel? | A second way to send what already has one |
| What if the van is offline, or a message is lost? | It waits and happens later, or needs that exact message to arrive |
| What does a press do when it can't get there? | Silence, or a late surprise |
| What does it hold up? | A press waits for the internet or a slow device |
| What if the other side is an older version? | It breaks until everything is installed |
| Which key opens it? | More than that key should |

"Where something new belongs" in the doc answers most of them.

## 3. Say how it fits

In the proposal, before code, with the answers to "What done means" (`CLAUDE.md`): the owner, the path, what happens offline, and anything in the design that changes. **If it doesn't fit,
stop and say so:** which decision it goes against, why the change needs it, and the closest thing that does fit. The owner decides.

## 4. Keep the doc true

A change to the design and to `docs/ARCHITECTURE.md` go in the same commit: its tables, its flows, and "Where it isn't even" when an exception
is added or gone. If a script could hold the new boundary, add it to `scripts/rules`.

## Reviewing against it

Report where the change departs from the design, and what that leads to. Line-level bugs are for a code review.
