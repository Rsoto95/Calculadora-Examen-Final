# SotoSmash partner API, version 1

For the FGC HN "Predicciones" integration. Code: `partner.py`, wired into `ssbu_lobby.py`. Tests: `test_partner.py`.
The API is off unless the lobby starts with `--partner-key`. Nothing here is deployed yet.

SotoCoin is fictional. It cannot be bought, sold or cashed out. Amounts are integers.

## Linking an account

1. The partner site sends the browser to `<sotosmash site>/enlazar?state=<state>`. `state` is the partner's own one-use value, 16 to 128 characters of `A-Z a-z 0-9 _ -`.
2. The member signs in on that SotoSmash page and confirms. The account key never leaves the browser and is never typed on the partner site.
3. The browser is sent to the partner's callback, fixed in the server's settings: `<callback>?code=<code>&state=<state>`.
4. The partner's server calls `exchange` with the code and the same state within 120 seconds. The code works once.

The answer carries the member's `subject`: a stable opaque id for that account. It is not the account id and it does not change when the member links again. Only people who already have a SotoSmash account can link.

## Signing a call

`POST <sotosmash site>/api/partner/<call>` with a JSON body and two headers:

- `X-Partner-Time`: unix seconds, within 120 seconds of the server's clock.
- `X-Partner-Sign`: hex HMAC-SHA256 of `<time>\n/api/partner/<call>\n<body bytes>` with the shared key.

HTTP 401: bad signature. 400: malformed. 503: not done or not known, so repeat the same call or use `inspect`. 200: the JSON answer, which is either the result or `{"error": "<code>"}`.

## Once only

Every writing call carries `op`, the partner's own id for it (1 to 96 characters of `A-Z a-z 0-9 _ . : -`).

- The same `op` with the same body returns the stored answer plus `"repeated": true` and moves nothing.
- The same `op` with a different body returns `{"error": "op_reused"}` and moves nothing.
- Answers with a `state` are stored. Answers that are `{"error": ...}` are not stored, so the call can be made again.

## Calls

| Call | Body | Answer |
|---|---|---|
| `exchange` | `code`, `state` | `subject`, `name`, `linked` (true when this call created or reopened the link) |
| `unlink` | `subject` | `linked: false`, `changed`, `held`. No new reservations for it; existing ones can still be released or settled. |
| `balance` | `subject` | `available` (reserved coins are already out of it), `held` (reserved through this API), `currency`, `at` |
| `reserve` | `op`, `subject`, `market`, `pick`, `amount` (1 to 1000) | `state: "held"`, `reservation` (equal to `op`), `held`, `available`; or `state: "rejected"` with `why` |
| `release` | `op`, `reservation`, `reason` | `state: "released"`, `amount`, `already`. On a reservation already released or settled: its state, `amount: 0`, `already: true`. |
| `settle` | `op`, `market`, `revision`, `items: [{reservation, credit}]` | `state: "settled"`, `pool`, `paid`, `remainder`, `reservations`; or `state: "rejected"` with `why` |
| `correct` | `op`, `settlement` (the settle's `op`), `reason`, `items: [{subject, delta}]` | `state: "corrected"`, `net`; `state: "review"` (nothing applied); or `state: "rejected"` |
| `inspect` | `op`, or `reservation` | `known: false`, or the stored kind, state and result |

Rules the server enforces:

- A reservation never takes a balance below zero. One account can have at most 5000 coins reserved at a time.
- A market is settled whole, in one call: `items` must name every reservation still held in that market (2000 at most), with a `credit` of 0 or more each. The credits can add up to the pool at most. All of it is applied, or none of it.
- A correction can never add up to more than the settlement's remainder. If an account cannot pay a negative delta, nothing is applied and the state is `review`.
- Stop switch: while the file `partner.pause` exists beside the database, `reserve` answers `{"error": "paused"}`. Every other call keeps working.

`why` values of a rejected `reserve`: `not_linked`, `no_account` (banned or gone), `limit`, `insufficient`.
`why` values of a rejected `settle`: `not_held`, `incomplete`, `over_pool`.
Error codes: `bad_request`, `bad_code`, `not_linked`, `no_account`, `op_reused`, `paused`, `unknown_reservation`, `unknown_settlement`, `not_found`.

## Synthetic examples

Reserve:

```json
{"op": "reserve:demo-pick-17:v1", "subject": "s_0f3a...", "market": "demo-set-8:winner:v1", "pick": "demo-pick-17", "amount": 10}
```
```json
{"op": "reserve:demo-pick-17:v1", "state": "held", "reservation": "reserve:demo-pick-17:v1", "market": "demo-set-8:winner:v1", "pick": "demo-pick-17", "held": 10, "available": 90, "currency": "SotoCoin"}
```
```json
{"op": "reserve:demo-pick-18:v1", "state": "rejected", "why": "insufficient", "available": 4}
```

Settle:

```json
{"op": "settle:demo-set-8:v1", "market": "demo-set-8:winner:v1", "revision": "r1", "items": [{"reservation": "reserve:demo-pick-17:v1", "credit": 20}, {"reservation": "reserve:demo-pick-21:v1", "credit": 0}]}
```
```json
{"op": "settle:demo-set-8:v1", "state": "settled", "market": "demo-set-8:winner:v1", "revision": "r1", "reservations": 2, "pool": 20, "paid": 20, "remainder": 0, "currency": "SotoCoin"}
```

## Not decided yet

- Pool distribution, ties, rounding and what happens to a remainder (today it is simply not paid to anyone).
- Reservation expiry: there is none. A reservation stays held until the partner releases or settles it.
- The limits above (1000 per reservation, 5000 held per account) are first values.
- People without a SotoSmash account cannot link.
- A free prediction makes no wallet call, so it needs only `exchange`.

## Version 1.1: web accounts (2026-12-18)

Someone without the game can have a SotoSmash account made from your page, with a user name and a password. Your
server sends both in a signed call. Never store or log the password, and never put it in a URL.

| Call | Body | Answer |
| --- | --- | --- |
| `register` | `username`, `password`, `ip`, `device` | `subject`, `name`, `created`, `available`, `currency` |
| `login` | `username`, `password` | `subject`, `name`, `username`, `linked_game` |

- `username`: 3 to 20 of `A-Z a-z 0-9 _`. Case is kept for display and ignored for uniqueness. A name a player of
  the game already uses is allowed, as a candidate (below).
- `password`: 8 to 128 characters. SotoSmash keeps only a salted scrypt of it.
- `ip`: the visitor's own address as your edge saw it (`CF-Connecting-IP`). It is required. Five web accounts per
  address, ever.
- `device`: the fingerprint of the visitor's browser, 64 lowercase hex characters (a SHA-256 your page works out from
  the browser's own traits). It is required. One web account per device, ever.
- A new web account starts with 1000 SotoCoins. Its `subject` works with `balance`, `reserve`, `release`, `settle`
  and `correct` like any other.
- A user name that is a player's name in the game is allowed, and `register` and `login` then answer
  `"candidate": true`: nobody has proved yet that the web account is that player's. Show such a name as not
  confirmed (never as the player). Only that player's own game account can link it (F1 > Online > Link account);
  from then on `candidate` is false and `linked_game` is true. Any other game account gets `name_other`.
- Later the person can link the web account from the game (F1 > Online > Link account). From then on the same
  `subject` is the game account: one wallet, the game account's name in `name`, and `linked_game` true.

Errors (`{"error": code}`, HTTP 200, nothing kept, the call can be made again):

| Code | Meaning |
| --- | --- |
| `bad_name` | the user name does not fit the rule |
| `weak_password` | the password is shorter than 8 or longer than 128 |
| `name_taken` | a web account has that name already |
| `too_many` | that address already made its 5 accounts, or today's total (200) is reached |
| `device_used` | that device already made its account |
| `bad_request` | `ip` or `device` is missing or malformed |
| `bad_login` | wrong user name or password (the same answer for both) |
| `locked` | 8 wrong passwords in a row: no password is taken for 15 minutes |
| `no_account` | the linked game account is banned |
