#!/usr/bin/env python3
"""bounty.py - (2026-12-22, owner: "Se busca (recompensas)") SE BUSCA: a player on a ranked win streak is wanted, and whoever
beats it in a ranked game takes a reward of SotoCoins that the game puts up (new coins: nobody loses any).

Rules (the constants below):
  - the streak: an account's ranked wins in a row in the season being played (games counted: 'ok' and 'left');
  - not counted for the streak (neither a win nor its end): a win against an account of the same home or PC
    (shop.same_home), and a win against the same rival past PAIR_DAY of them in one day;
  - from MIN wins in a row the player is wanted: COINS0 SotoCoins, STEP more for each further win, CAP at most;
  - the one that beats it in a ranked game gets them (once a game: coin_ledger's unique account + reason 'bounty' + the
    game's id), unless the two are of the same home or PC; the loss ends the streak by itself;
  - a game an admin takes back later (ladder.void): what was paid stays paid.

Nothing is kept here: a streak is worked out from the ladder's games (a cache, forgotten when one of its games settles and
after CACHE_S), so a restarted lobby knows the same streaks. Standard library only; used by ssbu_lobby.py (rate_told, the
HALL_ROSTER's "WT" block, the chat's lines, the main menu's banner); tested by test_bounty.py."""
import os

MIN = int(os.environ.get("SSBU_BOUNTY_MIN", "5"))         # wins in a row from which a player is wanted
COINS0, STEP, CAP = 100, 50, 500
PAIR_DAY = 2                                               # wins against one rival that count in a day
CACHE_S = 600.0
DAY = 24 * 3600.0
LOOK = 120                                                 # games looked back at most


def coins_of(streak):
    return 0 if streak < MIN else min(CAP, COINS0 + STEP * (streak - MIN))


class Bounty:
    def __init__(self, shop, ladder, log=None):
        self.shop, self.ladder, self.db, self.log = shop, ladder, ladder.db, log or (lambda s: None)
        self.cache = {}                                    # account -> (streak, when)

    def streak(self, acc, skip=None, fresh=False):
        """acc's ranked wins in a row now (skip: as if game id skip had not been played)"""
        acc = bytes(acc)
        now = self.ladder.now()
        hit = self.cache.get(acc)
        if skip is None and not fresh and hit is not None and now - hit[1] < CACHE_S:
            return hit[0]
        n, per, homes = 0, {}, {}
        for gid, p1, p2, winner, at in self.db.execute(
                "SELECT id, p1, p2, winner, at FROM games WHERE state IN ('ok', 'left') AND winner IN (0, 1) AND season = ?"
                " AND (p1 = ? OR p2 = ?) ORDER BY at DESC, id DESC LIMIT ?", (self.ladder.season(), acc, acc, LOOK)):
            if gid == skip or p1 is None or p2 is None:
                continue
            mine = 0 if bytes(p1) == acc else 1
            opp = bytes(p2 if mine == 0 else p1)
            if winner != mine:
                break
            if opp not in homes:
                homes[opp] = self.shop.same_home(acc, opp)
            if homes[opp]:
                continue
            k = (opp, int(at // DAY))
            per[k] = per.get(k, 0) + 1
            if per[k] <= PAIR_DAY:
                n += 1
        if skip is None:
            self.cache[acc] = (n, now)
        return n

    def settle(self, out):
        """A ranked game settled (ladder.apply's {account: outcome}, with 'gid' and 'won'). Pays the reward on the loser's
        head, if any. -> None, or {"winner", "loser", "streak_lost", "paid" (coins; 0: none, or already paid), "streak"
        (the winner's now), "new" (the winner is wanted from this game on)}"""
        if len(out) != 2:
            return None
        (a, oa), (b, ob) = out.items()
        if oa.get("state") not in ("ok", "left") or oa.get("gid") is None or oa.get("won") is None or bool(oa["won"]) == bool(ob.get("won")):
            return None
        winner, loser = (a, b) if oa["won"] else (b, a)
        gid = oa["gid"]
        lost = self.streak(loser, skip=gid)
        self.cache.pop(bytes(loser), None)
        self.cache.pop(bytes(winner), None)
        before = self.streak(winner, skip=gid)
        now_n = self.streak(winner, fresh=True)
        self.streak(loser, fresh=True)
        paid, coins = 0, coins_of(lost)
        if coins and not self.shop.same_home(winner, loser):
            name = (self.ladder.player(loser) or ("?",))[0]
            if self.shop.move(winner, coins, "bounty", str(gid), "se busca: %s (%d)" % (name, lost)):
                paid = coins
            self.db.commit()
            self.log("bounty: game %d: %s takes %d SotoCoins for ending %s's streak of %d%s"
                     % (gid, (self.ladder.player(winner) or ("?",))[0], coins, name, lost, "" if paid else " (paid before)"))
        return {"winner": winner, "loser": loser, "streak_lost": lost, "paid": paid, "streak": now_n,
                "new": before < MIN <= now_n, "was_wanted": lost >= MIN}
