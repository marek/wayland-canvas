# Apple's own push protocol for the remote screen

Date: 2026-10-31 13:00 EDT

## Context

A Mac's screen, shown as one window or windows one by one
([apps/remote-desktops.md](../intents/apps/remote-desktops.md)), speaks the
generic RFB 3.8 subset Screen Sharing also answers: zlib or ZRLE pictures,
one `FramebufferUpdateRequest` outstanding (two, after
[2026-10-31-1300's pipelining fix](../../src/remote/rfb/client.cpp)) at a
time. Apple's own Screen Sharing app does not poll this way: once connected,
it arms the Mac's screen to push a picture on its own, with no further
request, through a message of Apple's own
(`AutoFrameBufferUpdate`) that this session's RFB client does not send.

If this plan is built, a Mac's screen pushes its own changes to the canvas
the way Apple's viewer sees them, rather than waiting for this session to ask
again after every picture. The existing generic-RFB connection keeps working
unchanged for every case this does not cover.

Requirements, if built:

- Matches Apple's own viewer's behaviour for the cases this project already
  supports: the screen as one window, and windows one by one, both in
  Standard mode on the Mac's physical displays.
- Never a regression of the existing connection: a Mac, or a Screen Sharing
  version, that does not answer Apple's extended `ClientInit` falls back to
  what this session already does.
- A macOS update that changes this undocumented behaviour fails the
  connection cleanly, with a sentence on the account's row, rather than
  corrupting what is on screen.

Settled:

- This is not started as part of the pipelining fix it sits beside: that
  fix is the small, safe, already-shipped mitigation; this plan is the
  larger, separate, deliberately-deferred one, written up rather than built
  under the fatigue of the session that found the pipelining fix.
- The standard RFB `ContinuousUpdates` pseudo-encoding (`-313`) is not
  supported by Apple's server, by measurement: it answers `FramebufferUpdateRequest`
  the ordinary way and has never been observed to acknowledge `-313`. Apple's
  push mechanism is its own, different one.
- The reference for Apple's protocol is a third party's reverse-engineering,
  not Apple's own documentation: `andrewtheguy/zdesk`'s
  `docs/apple-vnc-889.md`, measured against macOS 26.5-26.6 between July and
  September 2026. Its own first lines say a macOS update is free to
  invalidate any of it.
- High Performance mode (a virtual display, HEVC over a media stream) is out
  of scope, as it already is for this project
  ([apps/remote-desktops.md](../intents/apps/remote-desktops.md), Out of
  scope). This plan is Standard mode only: the Mac's physical displays, zlib
  or ZRLE pictures.

Out of this plan: Apple's High Performance mode, Windows machines (RDP
through FreeRDP, unaffected by any of this), and reaching a Mac by any
protocol other than Screen Sharing's RFB.

## Design

### What Apple's protocol needs that the current client does not speak

Per the reverse-engineering doc, arming Apple's push mechanism needs all of
this, not `AutoFrameBufferUpdate` alone:

1. **Extended `ClientInit`**: `0x81` (bit `0x80` asks for the extended
   `ServerInit`) in place of the plain shared-flag byte this client sends
   today.
2. **Extended `ServerInit`**: 22 bytes of structure before the name (a
   capability bitmap naming which client message types the Mac accepts,
   among them `SetEncryption` and `AutoFrameBufferUpdate`), not the plain
   24-byte `ServerInit` this client reads today.
3. **A cleartext prelude**: `ViewerInfo`, `SetMode(control)` and
   `AutoPasteboard(start)`, then `SetEncryption` commands 1 and 2, before the
   Mac sends a rekey.
4. **A record layer**: every message after the rekey, both ways, wrapped as
   `u16 ciphertext_len` then `AES-128-CBC(u16 body_len || body || filler ||
   20-byte SHA1 integrity)`, one CBC context per direction for the session's
   life, reassembled across records since a message can span more than one.
5. **`AutoFrameBufferUpdate`** itself, armed at interval 0 (push on every
   change) once the record layer is up, and re-armed after every
   `AppleDisplayLayout` the Mac sends (a layout drops the arming silently;
   the pointer stops updating until it is re-armed).

None of 1-4 exist in this client today: `src/remote/rfb/client.cpp` speaks
plain RFB 3.8 throughout, with no record layer and no capability
negotiation. Building `AutoFrameBufferUpdate` alone, without the rest, is not
possible: the Mac does not offer it to a client that asked for the plain
`ServerInit`.

### Shape of the work, if taken on

- `remote/rfb/`: a record-layer codec (AES-128-CBC encrypt and decrypt, the
  per-direction sequence counters, the SHA1 integrity, reassembly across
  records) beside the existing ZRLE and zlib decoders.
- The client's state machine gains the extended `ClientInit`/`ServerInit`
  path, the cleartext prelude, and arms `AutoFrameBufferUpdate` once the
  record layer is confirmed; the plain path stays as the fallback for a
  server that refuses the extended `ClientInit`.
- The display-layout message (`AppleDisplayLayout`, `0x451`) needs reading
  for its own sake once arming depends on it, beyond what `DisplayInfo`
  already gives the windows-one-by-one feature.
- A unit test fixture for the record layer (known key, known plaintext,
  known ciphertext) and a scripted session exercising the extended
  handshake, matching how `test_remote_rfb.cpp` already scripts the plain
  one.
- A scenario proving a window still follows the Mac's screen with no
  `FramebufferUpdateRequest` sent after the first, which the pipelined
  fallback path still sends.

## Plan

- [ ] Decide whether to build this at all, given the cost above and that the
      protocol is reverse-engineered, undocumented and liable to break on a
      macOS update (the user)
- [ ] Re-confirm the reverse-engineered protocol details against a real Mac
      on the macOS version in use at the time, not only the archived
      research, before writing any wire code
- [ ] Implement the record layer codec, with a fixture test of known
      ciphertext
- [ ] Implement the extended `ClientInit`/`ServerInit` path, falling back to
      the plain one a Mac or Screen Sharing version that refuses it
- [ ] Implement the cleartext prelude and the rekey
- [ ] Implement `AutoFrameBufferUpdate`, armed at 0 after the record layer is
      up and re-armed on every `AppleDisplayLayout`
- [ ] Stop sending `FramebufferUpdateRequest` once armed; keep it for the
      fallback path
- [ ] Unit: the record layer's round trip; the extended handshake scripted
      end to end, including a Mac that refuses the extended `ClientInit`
- [ ] Scenario: a window stays live across several pushed pictures with no
      request sent after the first
- [ ] On a real Mac: the screen as one window and a window one by one, each
      staying live without visible polling, across a display sleep and wake
      and a user switch (which drops arming per the research) (the user)
- [ ] `docs/intents/apps/remote-desktops.md` updated for the push path and
      its fallback
- [ ] Warning-free build, every suite green, `tools/check.sh` clean
