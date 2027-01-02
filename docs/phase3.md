# Phase 3: the workgroup server and co-editing

The plan, and how far it is. Phase 3 follows Phase 2A (0.2.0-alpha2, [history/phase2a.md](history/phase2a.md)). The owner approved the plan on 2027-01-01; decisions since then are in [phase0/decisions.md](phase0/decisions.md).

| Document | What |
| --- | --- |
| [phase3/transform.md](phase3/transform.md) | How two changes made at the same time are put together. Its steps are called T1 to T12 |
| [phase3/server.md](phase3/server.md) | `gusd`, the protocol, the client, logins, roles, DOS client, administration. Its steps are called L1 to L20 |
| [phase3/dosmem.md](phase3/dosmem.md) | Step 0: where the memory of GUS-Lite goes, and the budget |
| [phase3/typing-position.md](phase3/typing-position.md) | What the figures for four users typing are worth |

## State (2027-01-02)

| Step of this plan | State | In detail |
| --- | --- | --- |
| 0 DOS memory inventory | **Done.** The new budget is 264 KB free in emu2; 292 KB were | dosmem.md |
| 1 Transform (SY-9) | **Built**: T1 to T10 and T12 | T11, packets that merge operations (SY-8), is not |
| 2 Journal written in place | **Not taken** | |
| 3 `gusd` and the remote back end | First form built: L1 to L6. Two sessions co-edit a text on the host and on one simulated CMMC-68 | L7 to L10 are next: what the server keeps, feeding, grants, the first rehearsals with measurements |
| 4 Logins, roles, presence, offline merge | The login (L3) and presence (L13) are built | L11 (roles, folders), L12 (the library at the client) and L14 (away and back) are not |
| 5 TCP and serial, administration | The serial layer (L4) is built | L15, L16 |
| 5a Securing the link | Not begun | |
| 6 DOS client | Not begun | L17, L18 |
| 7 Messages, shared stores, Chat | Not begun; needs its own design | L19 |
| 8 Gate G3, release 0.3.0-alpha1 | Not begun | L20 |

## Goal
- Gate G3: four CMMC-68 users and one PC user edit one document for an hour without divergence; stopping the server leaves every client working on its local copy.
- Rows in scope: SY-9 to SY-17, LT-12 to LT-14, AD-4 to AD-6, Chat. SY-18 to SY-23 stay out.

## Rules carried over
- Host first; three targets at each integration; full verification (about 7 minutes) before every push.
- Opus agents code; a Fable agent designs the transform and investigates when Opus fails.
- Honest misses are recorded as over, never hidden (DR-17).
- Anything that can take more than about 3 seconds shows a progress box (joining, catching up, resync, merge, first copy, opening); the estimate may be rough and need not be monotonic. Record of 2027-01-02 in phase0/decisions.md.

## Step 0: DOS memory inventory
Done: [dosmem.md](phase3/dosmem.md). The budget is a sentence now: GUS-Lite fits on 640 K with a named set of utilities loaded, and 160 KB are left for documents in Write. It replaces the limit of 208,896 resident bytes. Candidates 1, 3, 5 and 8 of its list of cuts are carried out. No other cut is made before the owner marks it.

## Step 1: transform (SY-9)
One transform for text, grid and record sets, on the operations the editors already emit, with a randomised fuzzer (`make fuzz`) and recorded sessions that all three targets replay. Packets merge operations with it (T11, closes the gap in SY-8).

## Step 2: journal written in place
Not taken (owner, 2027-01-01): built and measured; the gain was small and some worst cases were worse. See "The journal stays as it is" in phase0/decisions.md.

## Step 3: `gusd` and the remote back end over a Unix socket (SY-10, SY-11, SY-15)
- One process, one event loop, ordering of operations, snapshots, the cap on documents in memory.
- The client keeps one batch in flight; checksums detect divergence.
- First G3 rehearsal: host only, then four sessions and the server on one simulated CMMC-68.

## Step 4: logins, roles, presence (SY-13, SY-14), offline merge (SY-16)
- Challenge and response; roles checked on every operation; collaborators' cursors.
- Stopping and restarting the server, and a client that was away, are vignettes of the gate.

## Step 5: TCP and serial transports (SY-12), server administration (AD-4 to AD-6)
- The optional link cipher is built and its cost measured on the CMMC-68 and on DOS (cycles per byte, bytes resident); it ships switched off (None). Which cipher, and how the key is agreed, comes out of step 5a.

## Step 5a: experiments on securing the link (owner, 2027-01-01)
Background in phase0/decisions.md, "Securing the link". The shape to test: one key exchange per connection, then cheap protection of every message.
- **The exchange, once per connection.** (a) By the secure element planned for the CMMC-68: find out from the hardware project which part and which operations (most such parts do ECDH on P-256 and keep the private key), its time for one exchange, and how NetBSD reaches it; write the interface GUS needs so that it can be stubbed until the part exists. (b) In software where there is none (a CMMC-68 without the part, a PC): measure X25519 and P-256 on the 68010 and on an 8088/286 in cycles and seconds, once per connection, to see whether "wait some seconds at login" is bearable. (c) Without public keys: a session key derived from the login's shared secret and the two challenges. Say what each protects against and what not (a listener, a changed message, a false server, a stolen password file).
- **Every message.** Measure on the 68010 and on DOS, in cycles a byte and in bytes of code and data, against the cost of sending the byte at all: integrity only (a keyed check: SipHash, Chaskey, a truncated check from the stream cipher), and privacy with integrity (ChaCha with 8, 12 and 20 rounds, a Speck-based stream, with one of the checks). AES-CMAC and AES-CTR in software as the reference the owner expects to be too heavy. Designs built from add, rotate and exclusive-or only, as the specification asks; no table of more than a few hundred bytes.
- **What it does to the response.** The four-user figures and the server's time per batch with each candidate, at typing and at a large paste or a joining client's first copy (the worst case for bytes).
- **Levels to offer**, if the figures allow: none; integrity only; privacy and integrity. Which is the default is the owner's decision after the figures.
- **If nothing is cheap enough:** alternatives to look into: protecting only the login and the roles (integrity of the operations' headers, not their text); securing the link below GUS on links that can (a serial line in a locked room, a gateway machine that encrypts between sites); compression before the cipher to cut the bytes.
- Outcome: a table of figures and a recommendation, in a document of its own (linksec.md, beside server.md); nothing is switched on by default before the owner decides.

## Step 6: the DOS client (LT-12 to LT-14)
- Sized from the inventory of step 0: in overlays, or as a helper program, whichever leaves more for documents.
- Serial line with GUS framing first, mTCP second.
- The second DOS emulator is added to the rigs at the start of this step, with a regression comparison against emu2 on the existing smokes first. It also lets the "Two machines" vignette and YMODEM run on DOS (open decision 7 from alpha1).

## Step 7: messages, shared stores, Chat (SY-17)

## Step 8: Gate G3 on three targets, release 0.3.0-alpha1

## Known risks
- **Four users typing.** The budget of 165 ms is met without a server beside them (145 ms, error 4). What `gusd` on the same CMMC-68 costs is measured at L10, not assumed. By the estimate of server.md 4.9 two people can type into one document at the same time there, and a third fills the machine.
- **DOS memory.** The margin is 28 KB, and the size of mTCP is not known (L18).
- The transform: its random sessions must go on running with every change of it.

## Decisions of the owner (2027-01-01)
- The DOS resident limit may grow, as long as GUS-Lite fits a reasonable 640 K machine with a reasonable set of utilities.
- The Lite edition may lose cross-program features if that saves much memory.
- Link cipher: implemented and benchmarked on all three targets (step 5), but the setting defaults to None. Login by challenge and response stays always on.
- A second DOS emulator with a serial port and a network card joins the rigs (QEMU with FreeDOS, decided 2027-01-02), so the DOS client is tested over real serial and packet-driver links. emu2 stays for the unit tests and smokes.
- Since then (decisions.md): the four-user budget is 165 ms; mTCP is the TCP/IP of the DOS edition; the version on master is `0.3.0-dev`; no account changes over a link in this phase; no password on the server's own machine.

Questions that are still open are in server.md, section 10.1, each with a recommendation.
