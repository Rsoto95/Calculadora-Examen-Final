#!/usr/bin/env python3
"""Unit tests of tournament.py: brackets of 2 to 64 players played to the end with random winners (double elimination:
nobody out before two set losses, one champion, every player placed, standard places), byes, the grand final reset, the
stage procedure (strikes 1-2-1, bans, the loser's pick), the fighter order (the winner first), DQ, the organizer's
corrections, seeding (rating, random, manual) and the store (a lobby restarted in the middle of a tournament).
    python -m unittest tools/net/test_tournament.py        (standard library only)"""
import os
import json
import random
import sqlite3
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import tournament as T  # noqa: E402


def make(n, seed=1, rules=None, ratings=True):
    t = T.Tournament(1, "Test", "org", rules, salt=seed)
    for i in range(n):
        t.sign_up("p%02d" % i, "Player %d" % i, 2000 - i if ratings else None)
    return t


def play_game(t, sid, winner, rnd=None):
    """one game of set sid through the procedure: stage steps by whoever's turn it is, both ready, then the result"""
    p = t.proc(sid)
    a, b = t.view[sid]["p"]
    while p["phase"] in ("strike", "ban", "pick"):
        who = (a, b)[p["turn"]]
        free = [s for s in p["pool"] if s not in p["struck"]]
        t.stage_step(sid, who, (rnd or random).choice(free))
    first = t.first_pick(sid)
    order = [first, 1 - first] if first is not None else [0, 1]
    for side in order:
        t.ready(sid, (a, b)[side], 0xc100000000000000 + side)
    assert t.go(sid)
    return t.game_result(sid, winner)


def run(t, rnd):
    guard = 0
    while t.state == "running":
        live = [i for i, v in enumerate(t.view) if v["state"] in ("ready", "playing")]
        assert live, "running with nothing to play"
        sid = rnd.choice(live)
        play_game(t, sid, rnd.randrange(2), rnd)
        guard += 1
        assert guard < 5000


class ListedTest(unittest.TestCase):
    def test_finished_leaves_the_list(self):
        """(2026-12-16) a finished or cancelled tournament is in the games' list for 2 hours after its end, kept across a
        restart of the lobby; the lobby itself keeps it 2 days"""
        clock = [1000.0]
        db = sqlite3.connect(":memory:")
        st = T.Store(db, now=lambda: clock[0])
        t = st.create("Cup", "org", None)
        self.assertTrue(st.listed(t))
        t.state = "done"
        st.save(t)
        clock[0] += T.LIST_DONE_FOR - 60
        st.save(t)                                                  # (saved again later, the prizes: its end does not move)
        self.assertTrue(st.listed(t))
        clock[0] += 120
        self.assertFalse(st.listed(t))
        st2 = T.Store(db, now=lambda: clock[0])                    # (the lobby restarted)
        self.assertIn(t.id, st2.all)
        self.assertFalse(st2.listed(st2.all[t.id]))
        clock[0] = 1000.0 + T.LIST_DONE_FOR - 30
        self.assertTrue(st2.listed(st2.all[t.id]))


class OwnerRulesTest(unittest.TestCase):
    """(2026-12-05, owner) best of 3, top 8 and the finals best of 5, 3 stocks, rated, only the game's 8 legal stages"""
    GAME_STAGES = {"battle_field", "end", "animal_village", "battle_field_s", "poke_stadium2", "poke_kalos", "animal_city", "trail_castle"}

    def test_defaults(self):
        self.assertEqual((T.RULES["bo"], T.RULES["bo_top8"], T.RULES["bo_finals"], T.RULES["stocks"]), (3, 5, 5, 3))
        self.assertTrue(T.RULES["rated"])
        self.assertEqual(len(T.STARTERS), 5)
        self.assertEqual(set(T.STARTERS) | set(T.COUNTERPICKS), self.GAME_STAGES)

    def test_top8_and_finals_best_of_5(self):
        t = make(16)
        t.start()
        for s in t.sets:
            bo = t.best_of(s)
            same = sum(1 for x in t.sets if x["br"] == s["br"] and x["round"] == s["round"])
            last = max(x["round"] for x in t.sets if x["br"] == s["br"])
            want = 5 if s["br"] == "G" or s["round"] == last or same <= 2 else 3
            self.assertEqual(bo, want, s)
        self.assertIn(3, [t.best_of(s) for s in t.sets])          # (the early rounds of 16 are best of 3)
        self.assertEqual(t.best_of([s for s in t.sets if s["br"] == "W" and s["round"] == 1][0]), 3)


class SeedRatingNowTest(unittest.TestCase):
    def test_seeds_follow_the_ratings_of_now(self):
        # (2026-12-09, owner) the seeds are the ratings of now, not of the sign-up
        t = make(3, ratings=True)
        self.assertEqual([e["pid"] for e in t.entrants], ["p00", "p01", "p02"])
        now = {"p00": 1500.0, "p01": 1900.0, "p02": None}
        self.assertTrue(t.refresh_ratings(now.get))
        self.assertEqual([e["pid"] for e in t.entrants], ["p01", "p00", "p02"])
        self.assertFalse(t.refresh_ratings(now.get))
        now["p00"] = 2500.0
        t.rating_of = now.get
        t.start()                                       # (start reads them once more)
        self.assertEqual(t.entrants[0]["pid"], "p00")
        self.assertFalse(t.refresh_ratings(now.get))    # (the bracket is made: no more)


class PodSeedingTest(unittest.TestCase):
    # (2026-12-11, owner: the same sets every week) seed_mode "pods"
    def r1(self, t):
        return {frozenset((t.entrants[v["p"][0]]["pid"], t.entrants[v["p"][1]]["pid"])) for s, v in zip(t.sets, t.view)
                if s["br"] == "W" and s["round"] == 1 and None not in v["p"] and T.BYE not in v["p"]}

    def test_pods_keep_the_level(self):
        for salt in range(20):
            t = make(28, seed=salt)
            t.set_seed_mode("pods")
            for a, b in T.Tournament.pods(28):          # each pod holds exactly the players of those rating places
                self.assertEqual(sorted(e["pid"] for e in t.entrants[a:b]), ["p%02d" % i for i in range(a, b)])

    def test_draws_differ(self):
        seen = set()
        for salt in range(10):
            t = make(28, seed=salt)
            t.set_seed_mode("pods")
            t.start()
            seen.add(frozenset(self.r1(t)))
        self.assertGreater(len(seen), 5)               # (the same ratings, other first-round sets)

    def test_rating_mode_unchanged(self):
        a, b = make(28, seed=1), make(28, seed=2)
        a.start(); b.start()
        self.assertEqual(self.r1(a), self.r1(b))      # (rating: always the same sets, as before)

    def test_recent_sets_avoided(self):
        base = make(28, seed=7)
        base.start()
        recent = {k: 1 for k in self.r1(base)}         # last week's first round (rating seeds) met already
        hits = 0
        for salt in range(20):
            t = make(28, seed=salt)
            t.recent_of = lambda: recent
            t.set_seed_mode("pods")
            t.start()
            hits += len(self.r1(t) & set(recent))
            for a, b in T.Tournament.pods(28):
                self.assertEqual(sorted(e["pid"] for e in t.entrants[a:b]), ["p%02d" % i for i in range(a, b)])
        self.assertEqual(hits, 0)


class BracketTest(unittest.TestCase):
    def test_every_size_to_the_end(self):
        for n in range(2, 65):
            for rep in range(3):
                rnd = random.Random(n * 100 + rep)
                t = make(n, seed=rep)
                t.start()
                run(t, rnd)
                self.assertEqual(t.state, "done", n)
                losses = [0] * n
                for i, v in enumerate(t.view):
                    if v["state"] == "done":
                        losses[v["loser"]] += 1
                champ = t.champion()
                self.assertIsNotNone(champ)
                self.assertLessEqual(losses[champ], 1, n)
                self.assertEqual(sorted(x for i, x in enumerate(losses) if i != champ), sorted([2] * (n - 1)) if True else None, n)
                places = t.standings()
                self.assertEqual(len(places), n, n)
                self.assertEqual(sorted(e for _, e in places), list(range(n)))
                self.assertEqual([p for p, _ in places][:2], [1, 2], n)

    def test_standard_places_of_8(self):
        t = make(8)
        t.start()
        run(t, random.Random(5))
        self.assertEqual(sorted(p for p, _ in t.standings()), [1, 2, 3, 4, 5, 5, 7, 7])

    def test_byes_go_to_the_top_seeds(self):
        t = make(5)
        t.start()
        w1 = [v for s, v in zip(t.sets, t.view) if s["br"] == "W" and s["round"] == 1]
        byes = sorted(next(x for x in v["p"] if x != T.BYE) for v in w1 if T.BYE in v["p"])
        self.assertEqual(byes, [0, 1, 2])             # seeds 1-3 (5 players in a bracket of 8)
        self.assertEqual(sorted(v["p"] for v in w1 if T.BYE not in v["p"]), [[3, 4]])

    def test_first_round_pairs(self):
        t = make(8)
        t.start()
        w1 = [v["p"] for s, v in zip(t.sets, t.view) if s["br"] == "W" and s["round"] == 1]
        self.assertEqual(w1, [[0, 7], [3, 4], [1, 6], [2, 5]])

    def grand_final(self, losers_side_wins):
        t = make(2, rules={"bo": 1, "bo_top8": 1, "bo_finals": 1})
        t.start()
        play_game(t, 0, 0)                            # (winners final: seed 1 wins)
        g1 = len(t.sets) - 2
        self.assertEqual(t.view[g1]["p"], [0, 1])
        play_game(t, g1, 1 if losers_side_wins else 0)
        return t

    def test_grand_final_without_reset(self):
        t = self.grand_final(False)
        self.assertEqual(t.state, "done")
        self.assertEqual(t.view[-1]["state"], "skipped")
        self.assertEqual(t.champion(), 0)

    def test_grand_final_reset(self):
        t = self.grand_final(True)
        self.assertEqual(t.state, "running")
        self.assertEqual(t.view[-1]["state"], "ready")
        play_game(t, len(t.sets) - 1, t.view[-1]["p"].index(1))
        self.assertEqual((t.state, t.champion()), ("done", 1))
        self.assertEqual(t.standings(), [(1, 1), (2, 0)])

    def test_best_of(self):
        t = make(16, rules={"bo": 3, "bo_top8": 5, "bo_finals": 7})
        t.start()
        bo = {(s["br"], s["round"]): v["bo"] for s, v in zip(t.sets, t.view)}
        self.assertEqual(bo[("W", 1)], 3)
        self.assertEqual(bo[("W", 3)], 5)              # (winners semis: 4 players)
        self.assertEqual(bo[("W", 4)], 7)              # winners final
        self.assertEqual(bo[("L", max(r for b, r in bo if b == "L"))], 7)
        self.assertEqual(bo[("G", 1)], 7)

    def test_set_score(self):
        t = make(2, rules={"bo_finals": 3})
        t.start()
        self.assertEqual(play_game(t, 0, 0), "game")
        self.assertEqual(t.view[0]["state"], "playing")
        self.assertEqual(play_game(t, 0, 1), "game")
        self.assertEqual(play_game(t, 0, 0), "set")
        self.assertEqual(t.score(0), [2, 1])
        self.assertEqual(t.view[0]["winner"], 0)


class ProcedureTest(unittest.TestCase):
    def setUp(self):
        self.t = make(2)
        self.t.start()

    def test_strikes_1_2_1(self):
        p = self.t.proc(0)
        self.assertEqual((p["phase"], p["counts"]), ("strike", [1, 2, 1]))
        first = p["turn"]
        a = self.t.view[0]["p"]
        with self.assertRaises(T.Error):
            self.t.stage_step(0, a[1 - first], T.STARTERS[0])
        self.t.stage_step(0, a[first], T.STARTERS[0])
        self.assertEqual((p["turn"], p["left"]), (1 - first, 2))
        with self.assertRaises(T.Error):
            self.t.stage_step(0, a[1 - first], T.STARTERS[0])       # (struck already)
        self.t.stage_step(0, a[1 - first], T.STARTERS[1])
        self.t.stage_step(0, a[1 - first], T.STARTERS[2])
        self.assertEqual((p["turn"], p["left"]), (first, 1))
        self.t.stage_step(0, a[first], T.STARTERS[3])
        self.assertEqual((p["phase"], p["stage"]), ("chars", T.STARTERS[4]))
        with self.assertRaises(T.Error):
            self.t.stage_step(0, a[first], T.STARTERS[4])

    def test_first_striker_is_drawn(self):
        firsts = set()
        for salt in range(20):
            t = make(2, seed=salt)
            t.start()
            firsts.add(t.proc(0)["turn"])
        self.assertEqual(firsts, {0, 1})

    def test_bans_then_the_losers_pick_and_fighter_order(self):
        t, (a, b) = self.t, self.t.view[0]["p"]
        play_game(t, 0, 1)                            # (b won game 1)
        p = t.proc(0)
        self.assertEqual((p["phase"], p["turn"], p["left"], p["game"]), ("ban", 1, 3, 2))       # (3 bans, 2026-12-07)
        self.assertEqual(len(p["pool"]), len(T.STARTERS) + len(T.COUNTERPICKS))
        t.stage_step(0, b, "end")
        t.stage_step(0, b, "battle_field")
        t.stage_step(0, b, "animal_city")
        self.assertEqual((p["phase"], p["turn"]), ("pick", 0))
        with self.assertRaises(T.Error):
            t.stage_step(0, a, "end")                 # (banned)
        t.stage_step(0, a, "poke_kalos")
        self.assertEqual((p["phase"], p["stage"]), ("chars", "poke_kalos"))
        self.assertEqual(t.first_pick(0), 1)
        t.ready(0, a, 0xc1aa)                         # the loser chose before the winner: not yet
        t.ready(0, b, 0xc1bb)
        self.assertFalse(t.go(0))
        t.ready(0, a, 0xc1aa, confirm=True)           # ... until it saw the winner's fighter and confirmed
        self.assertTrue(t.go(0))
        self.assertEqual(t.game_result(0, 0), "game")
        self.assertEqual(t.results["0"]["games"][-1]["stage"], "poke_kalos")

    def test_loser_after_winner_needs_no_confirm(self):
        t, (a, b) = self.t, self.t.view[0]["p"]
        play_game(t, 0, 0)
        p = t.proc(0)
        while p["phase"] != "chars":
            who = (a, b)[p["turn"]]
            t.stage_step(0, who, next(s for s in p["pool"] if s not in p["struck"]))
        t.ready(0, a, 1)
        self.assertFalse(t.go(0))
        t.ready(0, b, 2)
        self.assertTrue(t.go(0))
        t.unready(0, a)                               # (the winner went back to change)
        self.assertFalse(t.go(0))

    def test_playing_ends_ready_until_the_result(self):
        t, (a, b) = self.t, self.t.view[0]["p"]
        p = t.proc(0)
        while p["phase"] != "chars":
            t.stage_step(0, (a, b)[p["turn"]], next(s for s in p["pool"] if s not in p["struck"]))
        t.ready(0, a, 1)
        t.ready(0, b, 2)
        self.assertTrue(t.playing(0))
        self.assertFalse(t.go(0))
        with self.assertRaises(T.Error):
            t.ready(0, a, 1)
        t.game_result(0, 0)
        self.assertEqual(t.proc(0)["phase"], "ban")

    def test_not_your_set(self):
        t = make(4)
        t.start()
        with self.assertRaises(T.Error):
            t.stage_step(0, 1, "end")                 # (set 0 is seed 1 v seed 4)


class OrganizerTest(unittest.TestCase):
    def test_dq_forfeits_the_rest(self):
        t = make(4)
        t.start()
        t.dq(3)                                       # seed 4 (in set 0 against seed 1)
        self.assertEqual(t.view[0]["state"], "forfeit")
        self.assertEqual(t.view[0]["winner"], 0)
        run(t, random.Random(2))
        self.assertEqual(t.state, "done")
        self.assertNotEqual(t.champion(), 3)

    def test_override_and_correction(self):
        t = make(4, rules={"bo": 1, "bo_top8": 1, "bo_finals": 1})
        t.start()
        t.override(0, 1)                              # (seed 4 beat seed 1, says the organizer)
        self.assertEqual(t.view[0]["winner"], 3)
        w2 = next(i for i, s in enumerate(t.sets) if s["br"] == "W" and s["round"] == 2)
        play_game(t, 1, 0)
        self.assertEqual(sorted(t.view[w2]["p"]), [1, 3])         # (set 1: seed 2 v seed 3, seed 2 won)
        play_game(t, w2, t.view[w2]["p"].index(3))
        t.override(0, 0)                              # a correction: seed 1 won after all
        self.assertEqual(sorted(t.view[w2]["p"]), [0, 1])
        self.assertNotIn(str(w2), t.results)          # (the later set's result had other players: dropped)
        t.override(0, None)
        self.assertEqual(t.view[0]["state"], "ready")

    def test_withdraw(self):
        t = make(3)
        t.withdraw("p01")
        self.assertEqual([e["pid"] for e in t.entrants], ["p00", "p02"])
        t.start()
        t.withdraw("p00")
        self.assertTrue(t.entrants[0]["dq"])
        with self.assertRaises(T.Error):
            t.sign_up("p09", "Late")


class StageTest(unittest.TestCase):
    """(2026-12-15) the set on the Tournament Room's stage: one at a time, never a set that is over"""
    def test_one_set_on_the_stage(self):
        t = make(4, rules={"bo": 1, "bo_top8": 1, "bo_finals": 1})
        t.start()
        self.assertIsNone(t.on_stage())
        t.put_on_stage(0)
        self.assertEqual(t.on_stage(), 0)
        t.put_on_stage(1)
        self.assertEqual(t.on_stage(), 1)
        self.assertEqual(t.featured(0), "")
        play_game(t, 1, 0)
        with self.assertRaises(T.Error):
            t.put_on_stage(1)                     # (over)
        t.put_on_stage(1, False)
        self.assertIsNone(t.on_stage())


class SeedingTest(unittest.TestCase):
    def test_rating_order_unrated_last(self):
        t = T.Tournament(1, "S", "org", salt=3)
        t.sign_up("a", "A", None)
        t.sign_up("b", "B", 1500)
        t.sign_up("c", "C", 1800)
        t.sign_up("d", "D", None)
        self.assertEqual([e["pid"] for e in t.entrants][:2], ["c", "b"])
        self.assertEqual(sorted(e["pid"] for e in t.entrants[2:]), ["a", "d"])

    def test_manual(self):
        t = make(4)
        t.move(3, 0)
        self.assertEqual((t.seed_mode, [e["pid"] for e in t.entrants]), ("manual", ["p03", "p00", "p01", "p02"]))
        t.sign_up("p09", "Late", 9999)                # (manual: a new player goes last, nothing moves)
        self.assertEqual(t.entrants[-1]["pid"], "p09")
        self.assertEqual(t.entrants[0]["pid"], "p03")
        t.start()
        self.assertEqual(t.view[0]["p"][0], 0)        # (seed 1 = p03)
        self.assertEqual(t.entrants[0]["pid"], "p03")
        with self.assertRaises(T.Error):
            t.move(0, 1)

    def test_modes(self):
        t = make(6)
        t.set_seed_mode("random")
        self.assertEqual(sorted(e["pid"] for e in t.entrants), ["p0%d" % i for i in range(6)])
        t.set_seed_mode("rating")
        self.assertEqual([e["pid"] for e in t.entrants], ["p0%d" % i for i in range(6)])
        with self.assertRaises(T.Error):
            t.set_seed_mode("best")

    def test_too_few(self):
        with self.assertRaises(T.Error):
            make(1).start()


class FailureTest(unittest.TestCase):
    """(2026-12-05, owner: "a game is cut, the internet drops, or it cannot be reported") the set never gets stuck"""
    def setUp(self):
        self.clock = [1000.0]
        self.t = T.Tournament(1, "F", "org", None, salt=1, now=lambda: self.clock[0])
        for i in range(2):
            self.t.sign_up("p%d" % i, "P%d" % i, 1500 - i)
        self.t.start()
        self.sid = next(i for i, v in enumerate(self.t.view) if v["state"] == "ready")

    def to_playing(self):
        t, sid = self.t, self.sid
        p = t.proc(sid)
        a, b = t.view[sid]["p"]
        while p["phase"] in ("strike", "ban", "pick"):
            t.stage_step(sid, (a, b)[p["turn"]], [s for s in p["pool"] if s not in p["struck"]][0])
        first = t.first_pick(sid)
        for side in ([first, 1 - first] if first is not None else [0, 1]):
            t.ready(sid, (a, b)[side], 0xc100000000000000 + side, confirm=True)
        self.assertTrue(t.go(sid))
        self.assertTrue(t.playing(sid))

    def test_disconnect_then_back_replays(self):
        t, sid = self.t, self.sid
        self.to_playing()
        self.assertEqual(t.disconnect(sid, 1)[0], "replay")
        self.assertEqual(t.proc(sid)["phase"], "chars")
        self.assertEqual(t.dc_left(sid), (1, 300))
        self.assertTrue(t.back(sid, 1))
        self.assertIsNone(t.dc_left(sid))
        self.assertEqual(t.score(sid), [0, 0])

    def test_disconnect_not_back_gives_the_game(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.disconnect(sid, 1)
        self.clock[0] += 301
        t.sweep()
        self.assertEqual(t.score(sid), [1, 0])
        self.assertIn("did not come back", t.results[str(sid)]["log"][-1][1])

    def test_second_disconnect_loses_the_game(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.disconnect(sid, 0)
        t.back(sid, 0)
        self.to_playing()
        self.assertEqual(t.disconnect(sid, 0)[0], "lost")
        self.assertEqual(t.score(sid), [0, 1])

    def test_dispute_waits_for_the_organizer(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.dispute(sid, {"why": "the two games disagree"})
        self.assertEqual(t.proc(sid)["phase"], "review")
        a = t.view[sid]["p"][0]
        with self.assertRaises(T.Error):
            t.ready(sid, a, 0xc100000000000000)
        self.assertFalse(t.go(sid))
        self.assertEqual([x[0] for x in t.flags()], [sid])
        t.sweep()
        self.assertEqual(t.proc(sid)["phase"], "review")             # (no clock decides it)
        t.decide(sid, 1)
        self.assertEqual(t.score(sid), [0, 1])
        self.assertEqual(t.flags(), [])

    def test_decide_replay_and_hold(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.hold(sid)
        self.assertEqual(t.proc(sid)["phase"], "review")
        t.decide(sid, -1)
        self.assertEqual(t.proc(sid)["phase"], "chars")
        self.to_playing()

    def test_problem_flags_and_goes_on(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.problem(sid, 0, 0)
        self.assertEqual(t.flags(), [(sid, 0, "P0 reported a problem: lag")])
        self.assertEqual(t.proc(sid)["phase"], "playing")

    def test_the_clock_survives_a_restart(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.disconnect(sid, 1)
        t2 = T.Tournament.from_dict(t.to_dict(), now=lambda: self.clock[0])
        self.assertEqual(t2.dc_left(sid), (1, 300))
        self.clock[0] += 301
        t2.sweep()
        self.assertEqual(t2.score(sid), [1, 0])


class CutTest(FailureTest):
    """(2026-12-06, owner) a cut game: Play again / Dispute, the organizer or a mod. (2026-12-18, owner) the two players
    agree alone (again / the game is one's), 2 min; no agreement: a mod, never the lobby (its rule: Ranked Room matches only)"""
    def test_both_play_again(self):
        t, sid = self.t, self.sid
        self.to_playing()
        self.assertEqual(t.cut(sid, "a desync", [2, 3])[0], "cut")
        self.assertEqual(t.proc(sid)["phase"], "cut")
        with self.assertRaises(T.Error):
            t.ready(sid, t.view[sid]["p"][0], 0xc100000000000000)
        self.assertIsNone(t.cut_choice(sid, 0, 1))
        self.assertEqual(t.cut_choice(sid, 1, 1), "replay")
        self.assertEqual(t.proc(sid)["phase"], "chars")
        self.assertIsNone(t.cut_left(sid))
        self.to_playing()

    def test_dispute_then_mod_decides(self):
        t, sid = self.t, self.sid
        t.set_mod("mod1", "Mod One", True)
        self.assertTrue(t.is_staff("mod1"))
        self.assertTrue(t.is_staff("org"))
        self.assertFalse(t.is_staff("p0"))
        self.to_playing()
        t.cut(sid, "a player left the match", [1, 3])
        self.assertEqual(t.cut_choice(sid, 1, 2), "review")
        self.assertEqual(t.proc(sid)["phase"], "review")
        self.assertEqual([x[0] for x in t.flags()], [sid])
        with self.assertRaises(T.Error):
            t.cut_choice(sid, 0, 1)                              # (in review: no more Play again)
        t.decide(sid, 0)
        self.assertEqual(t.score(sid), [1, 0])
        self.assertEqual(t.flags(), [])

    def test_rule_before_the_first_stock_replays(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.cut(sid, "a disconnection", [3, 3], culprit=0)
        self.assertIsNone(t.cut_rule(sid)[0])
        self.clock[0] += 301
        t.sweep()                                                # (2026-12-18: the lobby decides nothing: a mod does)
        self.assertEqual(t.score(sid), [0, 0])
        self.assertEqual(t.proc(sid)["phase"], "review")

    def test_rule_culprit_behind_or_tied_loses(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.cut(sid, "a disconnection", [2, 2], culprit=1)
        self.assertEqual(t.cut_rule(sid)[0], 0)
        self.clock[0] += 119
        t.sweep()
        self.assertEqual(t.proc(sid)["phase"], "cut")            # (2 minutes to agree)
        self.clock[0] += 2
        t.sweep()
        self.assertEqual(t.proc(sid)["phase"], "review")         # (no agreement: a mod, never the lobby)
        self.clock[0] += 3600
        t.sweep()
        self.assertEqual(t.score(sid), [0, 0])
        self.assertEqual([x[0] for x in t.flags()], [sid])
        t.decide(sid, 0)
        self.assertEqual(t.score(sid), [1, 0])

    def test_rule_culprit_ahead_replays(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.cut(sid, "a disconnection", [3, 1], culprit=0)
        self.assertIsNone(t.cut_rule(sid)[0])

    def test_rule_no_culprit_more_stocks_wins_even_replays(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.cut(sid, "a desync", [1, 2])
        self.assertEqual(t.cut_rule(sid)[0], 1)
        t.cut_choice(sid, 0, 2)                                  # (a mod called: it waits for the mod, whatever the time)
        self.clock[0] += 301
        t.sweep()
        self.assertEqual(t.score(sid), [0, 0])
        t.decide(sid, 1)
        self.assertEqual(t.score(sid), [0, 1])
        self.to_playing()
        t.cut(sid, "a desync", [2, 2])
        self.assertIsNone(t.cut_rule(sid)[0])
        self.assertEqual(t.auto_cut(sid)[1], None)
        self.assertEqual(t.proc(sid)["phase"], "chars")

    def test_unknown_stocks_replay(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.cut(sid, "no result from either game", None, culprit=1)
        self.assertIsNone(t.cut_rule(sid)[0])

    def test_the_two_agree_alone(self):
        """(2026-12-18, owner) the two players choosing the same decide the game without a mod"""
        t, sid = self.t, self.sid
        self.to_playing()
        t.cut(sid, "a desync", [1, 3])
        self.assertIsNone(t.cut_choice(sid, 0, 3))               # (side 0: "the game is side 0's")
        self.assertIsNone(t.cut_choice(sid, 1, 4))               # (side 1: "it is mine": they do not agree, it waits)
        self.assertEqual(t.proc(sid)["phase"], "cut")
        self.assertEqual(t.cut_choice(sid, 0, 4), "game")        # (side 0 changes its mind: the same: done)
        self.assertEqual(t.score(sid), [0, 1])
        self.assertEqual(t.flags(), [])
        self.assertIsNone(t.cut_left(sid))

    def test_agree_on_the_game_that_ended(self):
        """(2026-12-18) between two games either player reports the game that just ended: the same agreement"""
        t, sid = self.t, self.sid
        with self.assertRaises(T.Error):
            t.agree_open(sid, 0, 0)                              # (no game ended yet)
        t.game_result(sid, 0)
        self.assertEqual(t.score(sid), [1, 0])
        t.agree_open(sid, 1, 1)
        self.assertEqual(t.proc(sid)["phase"], "cut")
        self.assertEqual(t.cut_choice(sid, 1, 4), None)
        self.assertEqual(t.cut_choice(sid, 0, 4), "game")        # (both: it was side 1's)
        self.assertEqual(t.score(sid), [0, 1])
        self.assertNotIn(t.proc(sid)["phase"], ("cut", "review"))
        with self.assertRaises(T.Error):
            t.agree_open(sid, 1, 1)                              # (once per player and game)
        t.agree_open(sid, 0, 0)
        t.cut_choice(sid, 0, 1)
        self.assertEqual(t.cut_choice(sid, 1, 1), "replay")      # (both: it does not count)
        self.assertEqual(t.score(sid), [0, 0])
        self.assertEqual(t.proc(sid)["game"], 1)
        t.game_result(sid, 0)
        t.agree_open(sid, 1, 3)
        self.assertEqual(t.cut_choice(sid, 1, 2), "review")      # (a mod called)
        t.decide(sid, 1)                                         # (the mod: it was side 1's)
        self.assertEqual(t.score(sid), [0, 1])
        self.assertEqual(t.flags(), [])

    def test_second_cut_by_the_same_player_loses_at_once(self):
        t, sid = self.t, self.sid
        self.to_playing()
        t.cut(sid, "a disconnection", [3, 3], culprit=1)
        t.cut_choice(sid, 0, 1)
        t.cut_choice(sid, 1, 1)
        self.to_playing()
        self.assertEqual(t.cut(sid, "a disconnection", [3, 3], culprit=1)[0], "lost")
        self.assertEqual(t.score(sid), [1, 0])

    def test_cut_survives_a_restart(self):
        t, sid = self.t, self.sid
        t.set_mod("mod1", "Mod One", True)
        self.to_playing()
        t.cut(sid, "a desync", [1, 3])
        t2 = T.Tournament.from_dict(t.to_dict(), now=lambda: self.clock[0])
        self.assertEqual(t2.proc(sid)["phase"], "cut")
        self.assertEqual(t2.cut_left(sid), 120)
        self.assertTrue(t2.is_staff("mod1"))
        self.clock[0] += 301
        t2.sweep()
        self.assertEqual(t2.score(sid), [0, 0])                  # (2026-12-18: a mod decides, never the lobby)
        self.assertEqual(t2.proc(sid)["phase"], "review")

    def test_mods_are_not_shared_between_tournaments(self):
        a = T.Tournament(2, "A", "org", None, salt=1)
        b = T.Tournament(3, "B", "org", None, salt=1)
        a.set_mod("m", "M", True)
        self.assertFalse(b.is_staff("m"))
        with self.assertRaises(T.Error):
            a.set_mod("org", "Org", True)


class StoreTest(unittest.TestCase):
    def test_restart_in_the_middle(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "ladder.db")
            db = sqlite3.connect(path)
            st = T.Store(db)
            t = st.create("Weekly", "org", {"bo": 1})
            for i in range(6):
                t.sign_up("p%d" % i, "P%d" % i, 1500 + i)
            t.start()
            live = [i for i, x in enumerate(t.view) if x["state"] == "ready"]
            play_game(t, live[0], 1)
            p = t.proc(live[1])
            a = t.view[live[1]]["p"][p["turn"]]
            t.stage_step(live[1], a, p["pool"][0])
            st.save(t)
            v = (t.version, [x["p"] for x in t.view], t.proc(live[1])["struck"])
            db.close()
            db = sqlite3.connect(path)
            st2 = T.Store(db)
            t2 = st2.get(t.id)
            self.assertEqual((t2.version, [x["p"] for x in t2.view], t2.proc(live[1])["struck"]), v)
            run(t2, random.Random(1))
            st2.save(t2)
            self.assertEqual(st2.get(t.id).state, "done")         # (finished: still shown, for a while)
            self.assertEqual(st2.load(t.id).state, "done")
            self.assertEqual(st2.recent(), [t.id])
            db.close()


class ClockTest(unittest.TestCase):
    """(2026-11-02) check-in, the stage step's time limit, no-shows, featured sets"""

    def clock(self):
        self.t_now = [1000.0]
        return lambda: self.t_now[0]

    def test_checkin_leaves_out_who_did_not(self):
        t = make(4)
        t.open_checkin()
        for pid in ("p00", "p01", "p02"):
            t.check_in(pid)
        t.sign_up("late", "Late", None)               # (a sign-up during the check-in is checked in)
        t.start()
        self.assertEqual(sorted(e["pid"] for e in t.entrants), ["late", "p00", "p01", "p02"])

    def test_checkin_needs_it_open(self):
        t = make(2)
        with self.assertRaises(T.Error):
            t.check_in("p00")

    def test_stage_turn_times_out(self):
        now = self.clock()
        t = T.Tournament(1, "T", "org", {"turn_for": 60, "noshow": 0}, salt=1, now=now)
        for i in range(2):
            t.sign_up("p%d" % i, "P%d" % i, None)
        t.start()
        sid = next(i for i, v in enumerate(t.view) if v["state"] == "ready")
        p = t.proc(sid)
        self.assertEqual(p["phase"], "strike")
        self.t_now[0] += 61
        done = t.sweep()
        self.assertTrue(done and "timed out" in done[0][1])
        self.assertEqual(len(t.proc(sid)["struck"]), 1)

    def test_noshow(self):
        now = self.clock()
        t = T.Tournament(1, "T", "org", {"noshow": 600, "noshow_first": 600, "turn_for": 0}, salt=1, now=now)
        for i in range(2):
            t.sign_up("p%d" % i, "P%d" % i, None)
        t.start()
        sid = next(i for i, v in enumerate(t.view) if v["state"] == "ready")
        a, b = t.view[sid]["p"]
        p = t.proc(sid)
        while p["phase"] in ("strike", "ban", "pick"):
            t.stage_step(sid, (a, b)[p["turn"]], [x for x in p["pool"] if x not in p["struck"]][0])
        t.ready(sid, a, 0xc100000000000001)          # (only a came to the set-up)
        self.t_now[0] += 300
        self.assertEqual(t.sweep(), [])
        self.t_now[0] += 400
        done = t.sweep()
        self.assertTrue(done and "no-show" in done[0][1])
        self.assertEqual(t.view[sid]["winner"], a)
        t.override(sid, None)                         # (the organizer can undo it)
        self.assertIn(t.view[sid]["state"], ("ready", "playing"))

    def test_idle_dq(self):
        """(2026-12-16, owner: "hay que dar dq si no tocan control ni nada en 8 mins mientras pickean stage y escogen jugador")"""
        now = self.clock()
        t = T.Tournament(1, "T", "org", {"turn_for": 0}, salt=1, now=now)
        self.assertEqual(t.rules["idle_dq"], 480)
        for i in range(4):
            t.sign_up("p%d" % i, "P%d" % i, None)
        t.start()
        sid = next(i for i, v in enumerate(t.view) if v["state"] == "ready")
        a, b = t.view[sid]["p"]
        self.stages(t, sid)
        t.acted(sid, a); t.ready(sid, a, 0xc100000000000001)
        t.acted(sid, b); t.seen_at_setup(sid, b)       # (b came, then does nothing: no no-show, the idle clock)
        self.assertEqual([k for k, _ in t.idle_left(sid)], [1])
        self.t_now[0] += 300
        self.assertEqual(t.sweep(), [])
        self.t_now[0] += 80
        done = t.sweep()                               # (the warning, 100 s before)
        self.assertTrue(done and "warned" in done[0][1], done)
        self.assertFalse(t.entrants[b]["dq"])
        self.t_now[0] += 101
        done = t.sweep()
        self.assertTrue(any("DQ" in w for _, w in done), done)
        self.assertFalse(t.entrants[b]["dq"])          # (the set only: b drops to the losers bracket, still in)
        self.assertEqual(t.view[sid]["winner"], a)
        self.assertTrue(any(b in v["p"] and t.sets[i]["br"] == "L" for i, v in enumerate(t.view)))

    def test_idle_step_resets(self):
        """a step of the player itself starts its 8 min again; a ladder match has no idle DQ"""
        now = self.clock()
        t = T.Tournament(1, "T", "org", {"turn_for": 0}, salt=1, now=now)
        for i in range(2):
            t.sign_up("p%d" % i, "P%d" % i, None)
        t.start()
        sid = next(i for i, v in enumerate(t.view) if v["state"] == "ready")
        a, b = t.view[sid]["p"]
        self.stages(t, sid)
        t.seen_at_setup(sid, a); t.seen_at_setup(sid, b)
        self.t_now[0] += 400
        t.acted(sid, a); t.acted(sid, b)
        self.t_now[0] += 400
        t.sweep()
        self.assertFalse(t.entrants[a]["dq"] or t.entrants[b]["dq"])
        self.t_now[0] += 100
        t.sweep()
        self.assertEqual(t.view[sid]["state"], "done")  # (both idle: one loses the set, nobody is out of the tournament)
        self.assertFalse(t.entrants[a]["dq"] or t.entrants[b]["dq"])

    def test_noshow_first_set_longer(self):
        """(2026-12-05, owner) 15 min to show up for a player's first set, 5 for the next ones; the countdown"""
        now = self.clock()
        t = T.Tournament(1, "T", "org", {"turn_for": 0}, salt=1, now=now)
        self.assertEqual((t.rules["noshow_first"], t.rules["noshow"]), (900, 300))
        for i in range(4):
            t.sign_up("p%d" % i, "P%d" % i, None)
        t.start()
        first = [i for i, v in enumerate(t.view) if v["state"] == "ready"]
        self.assertEqual(len(first), 2)
        self.assertEqual(t.noshow_for(first[0]), 900)
        a, b = t.view[first[0]]["p"]
        self.stages(t, first[0])
        t.ready(first[0], a, 0xc100000000000001)
        left, came = t.noshow_left(first[0])
        self.assertEqual((left, came), (900, 0))
        self.t_now[0] += 600
        self.assertEqual(t.sweep(), [])                 # (10 min: still in time for a first set)
        for sid in first:                               # (both first sets over)
            t.override(sid, 0)
        nxt = [i for i, v in enumerate(t.view) if v["state"] == "ready" and i not in first]
        wf = next(i for i in nxt if all(e in (t.view[first[0]]["winner"], t.view[first[1]]["winner"]) for e in t.view[i]["p"]))
        self.assertEqual(t.noshow_for(wf), 300)
        c, d = t.view[wf]["p"]
        self.stages(t, wf)
        t.ready(wf, c, 0xc100000000000001)
        self.t_now[0] += 301
        done = t.sweep()
        self.assertTrue(any(s == wf and "no-show" in w for s, w in done), done)

    @staticmethod
    def stages(t, sid):
        a, b = t.view[sid]["p"]
        p = t.proc(sid)
        while p["phase"] in ("strike", "ban", "pick"):
            t.stage_step(sid, (a, b)[p["turn"]], [x for x in p["pool"] if x not in p["struck"]][0])

    def test_noshow_neither_came(self):
        """(2026-12-05, owner) neither player showed up in time: one of them goes on, drawn at random"""
        now = self.clock()
        t = T.Tournament(1, "T", "org", {"turn_for": 0}, salt=1, now=now)
        for i in range(2):
            t.sign_up("p%d" % i, "P%d" % i, None)
        t.start()
        sid = next(i for i, v in enumerate(t.view) if v["state"] == "ready")
        self.assertEqual(t.noshow_left(sid), (900, None))
        self.t_now[0] += 901
        done = t.sweep()
        self.assertTrue(done and "at random" in done[0][1], done)
        self.assertIn(t.view[sid]["winner"], t.view[sid]["p"])

    def test_start_time(self):
        now = self.clock()
        t = T.Tournament(1, "T", "org", None, salt=1, now=now)
        t.set_start(1000 + 3600)
        self.assertEqual(t.rules["start_at"], 4600)
        with self.assertRaises(T.Error):
            t.set_start(1000 + 200 * 86400)
        t.set_start(0)
        self.assertEqual(t.rules["start_at"], 0)

    def test_feature(self):
        t = make(2)
        t.start()
        t.feature(0, "ab-12c")
        self.assertEqual(t.featured(0), "AB12C")
        t.feature(0, "")
        self.assertEqual(t.featured(0), "")


class PrizesAndAnnouncementsTest(unittest.TestCase):
    """(2026-12-08, owner) a tournament's prizes (rating points of the top 3) and the main menu's banners"""

    def test_prizes_of(self):
        self.assertEqual(T.prizes_of("150,100,50"), [150, 100, 50])
        self.assertEqual(T.prizes_of([150, 0, 0]), [150])
        self.assertEqual(T.prizes_of(None), [])
        self.assertEqual(T.prizes_of([0, 0, 0]), [])
        self.assertRaises(T.Error, T.prizes_of, [900])
        self.assertEqual(T.prize_chips([150, 100, 50]), ["1º  +150 pts", "2º  +100 pts", "3º  +50 pts"])

    def test_a_scheduled_tournament_announces_itself(self):
        t = make(3, rules={"start_at": 2000000000, "prizes": [150, 100, 50]})
        t.name = "Torneo del jueves"
        ad = T.tourney_ad(t)
        self.assertEqual((ad["title"], ad["when"], ad["tid"], ad["art"]), ("Torneo del jueves", 2000000000, 1, "stage:battle_field"))
        self.assertIn("Inscríbete", ad["sub"])
        self.assertEqual(ad["chips"][0], "1º  +150 pts")
        t.rules["no_ad"] = True
        self.assertIsNone(T.tourney_ad(t))
        t.rules["no_ad"] = False
        t.rules["start_at"] = 0
        self.assertIsNone(T.tourney_ad(t))                         # (no start time: no banner)
        t.rules["start_at"] = 2000000000
        t.start()
        self.assertIsNone(T.tourney_ad(t))                         # (running: the sign-ups are closed)

    def test_announcements(self):
        with tempfile.TemporaryDirectory() as d:
            db = sqlite3.connect(os.path.join(d, "ladder.db"))
            now = [1000000.0]
            st = T.Announcements(db, now=lambda: now[0])
            self.assertRaises(T.Error, st.save, {"title": "  "})
            self.assertRaises(T.Error, st.save, {"title": "x", "art": "../../etc"})
            a = st.save({"title": "Nueva versión\x1f", "sub": "Actualiza desde F1", "chips": ["a", "", "b", "c", "d"], "style": "pink"})
            self.assertEqual((a["title"], a["chips"], a["style"]), ("Nueva versión", ["a", "b"], "gold"))
            b = st.save({"title": "Torneo", "when": int(now[0]) + 3600, "style": "red", "art": "stage:end"})
            self.assertEqual([x["id"] for x in st.live()], [a["id"], b["id"]])
            st.save({"title": "Torneo!", "when": b["when"], "style": "red"}, b["id"])
            self.assertEqual(T.Announcements(db).all()[1]["title"], "Torneo!")   # (kept in the database)
            now[0] += 3600 + T.AD_AFTER_WHEN + 1
            self.assertEqual([x["id"] for x in st.live()], [a["id"]])            # (2 h after its time: gone)
            st.delete(a["id"])
            self.assertEqual(st.live(), [])
            db.close()

    def test_ads_for(self):
        t = make(2, rules={"start_at": 12000, "prizes": [150]})
        manual = [{"id": 1, "title": "Sin hora", "when": 0, "until": 0, "tid": 0},
                  {"id": 2, "title": "Pronto", "when": 10000, "until": 0, "tid": 0},
                  {"id": 3, "title": "Pasado", "when": 10, "until": 0, "tid": 0}]
        got = T.ads_for(manual, [t], 9000)                         # ("Pasado": 2 h after its time already)
        self.assertEqual([x["title"] for x in got], ["Pronto", "Torneo: Test", "Sin hora"])
        mine = manual + [{"id": 4, "title": "Mi anuncio del torneo", "when": 12000, "until": 0, "tid": t.id}]
        self.assertNotIn("Torneo: Test", [x["title"] for x in T.ads_for(mine, [t], 9000)])     # (the organizer's replaces it)


class StuckSetTest(unittest.TestCase):
    """(2026-12-12, owner: "la partida te puede quedar ahi colgando y eso no te deja jugar ranked rooms") a one-set match
    (Ranked queue, moneymatch) nobody plays ends by itself, and a player can cancel it before its first game"""
    def setUp(self):
        self.clock = [1000.0]
        self.t = T.Tournament(1, "Moneymatch: Chino vs Hitboy", "", {"kind": "ladder", "bo": 5, "bo_top8": 5, "bo_finals": 5,
                                                                    "checkin": False, "noshow": 120, "noshow_first": 120, "turn_for": 60},
                              salt=1, now=lambda: self.clock[0])
        for i, n in enumerate(("Chino", "Hitboy")):
            self.t.sign_up("p%d" % i, n, 1400 - i)
        self.t.start()

    def wait(self, secs, step=10):
        out = []
        for _ in range(int(secs // step)):
            self.clock[0] += step
            out += self.t.sweep()
        return out

    def test_nobody_comes_the_match_is_cancelled(self):
        self.t.proc(0)
        self.assertEqual(self.wait(110), [(0, "a stage step timed out: battle_field")])     # (the clock's own strike)
        self.assertEqual(self.t.state, "running")
        self.assertIn((0, "no-show of both: the match is cancelled"), self.wait(20))
        self.assertEqual(self.t.state, "cancelled")
        self.assertEqual(self.t.games_played(0), 0)

    def test_one_comes_it_wins_by_no_show(self):
        self.t.proc(0)
        self.t.seen_at_setup(0, 1)
        self.wait(130)
        self.assertEqual((self.t.state, self.t.results["0"]["by"], self.t.view[0]["winner"]), ("done", "noshow", 1))

    def test_the_clocks_steps_are_no_progress(self):
        t = self.t
        p = t.proc(0)
        t.stage_step(0, t.view[0]["p"][p["turn"]], "battle_field")
        self.assertEqual(t.stalled(0), 0)
        t.seen_at_setup(0, 0), t.seen_at_setup(0, 1)        # (both came: the no-show rule is over, only "stalled" is left)
        self.wait(300)
        self.assertEqual(t.state, "running")
        self.assertEqual(t.stalled(0), 300)                 # (the stage steps the clock made meanwhile did not reset it)

    def test_no_stall_during_a_fight(self):
        t = self.t
        p = t.proc(0)
        a, b = t.view[0]["p"]
        while p["phase"] in ("strike", "ban", "pick"):
            t.stage_step(0, (a, b)[p["turn"]], [s for s in p["pool"] if s not in p["struck"]][0])
        for side in (0, 1):
            t.ready(0, (a, b)[side], 0xc100000000000000 + side, confirm=True)
        self.assertTrue(t.go(0) and t.playing(0))
        self.clock[0] += 400
        self.assertIsNone(t.stalled(0))
        t.game_result(0, 0)
        self.assertEqual((t.stalled(0), t.games_played(0)), (0, 1))

    def test_a_player_cancels_before_the_first_game(self):
        t = self.t
        self.assertEqual(t.leave_left(0), 60)
        with self.assertRaises(T.Error):
            t.leave_set(0, 0)
        self.clock[0] += 61
        t.leave_set(0, 0)
        self.assertEqual(t.state, "cancelled")

    def test_no_cancel_after_a_game(self):
        t = self.t
        play_game(t, 0, 1)
        self.clock[0] += 61
        self.assertIsNone(t.leave_left(0))
        with self.assertRaises(T.Error):
            t.leave_set(0, 0)
        self.assertEqual(t.state, "running")

    def test_a_brackets_set_is_not_cancelled_by_a_player(self):
        t = make(4)
        t.start()
        sid = next(i for i, v in enumerate(t.view) if v["state"] == "ready")
        self.assertIsNone(t.leave_left(sid))


class ArenaTest(unittest.TestCase):
    """(2026-12-12) the arena: a tournament by time, entered at any moment, a point per set won"""
    def setUp(self):
        self.clock = [1000.0]
        self.t = T.Tournament(7, "Arena del sabado", "org", {"kind": "arena", "duration": 3 * 3600}, salt=1, now=lambda: self.clock[0])
        for n in ("A", "B", "C", "D"):
            self.t.sign_up(n, n, 1500)
        self.t.start()

    def test_starts_without_a_bracket_and_ends_by_time(self):
        t = self.t
        self.assertEqual((t.state, t.sets, t.arena_left()), ("running", [], 3 * 3600))
        self.assertEqual(t.standings(), [])
        self.clock[0] += 3 * 3600
        self.assertEqual(t.arena_left(), 0)
        self.assertEqual(t.arena_pairs(["A", "B"]), [])          # (no new set once the time is over)

    def test_an_empty_arena_starts(self):
        t = T.Tournament(8, "Vacia", "org", {"kind": "arena", "duration": 3600}, now=lambda: self.clock[0])
        t.start()
        self.assertEqual(t.state, "running")
        t.sign_up("Z", "Z", None)                                 # (late: while it runs)
        self.assertEqual(t.find("Z"), 0)

    def test_pairs_by_points_and_not_the_same_rival_again(self):
        t = self.t
        self.assertEqual(t.arena_pairs(["A", "B", "C", "D"]), [("A", "B"), ("C", "D")])
        t.arena_record(101, "A", "B", "A", (2, 0))
        t.arena_record(102, "C", "D", "C", (2, 1))
        self.assertEqual(t.arena_pairs(["A", "B", "C", "D"]), [("A", "C"), ("B", "D")])     # (winners meet; no rematch)
        self.assertEqual(t.arena_pairs(["A", "B"]), [])          # (only its last rival is free: it waits ...)
        self.clock[0] += 31
        self.assertEqual(t.arena_pairs(["A", "B"]), [("A", "B")])                           # (... 30 s, then again)

    def test_pause_and_back(self):
        t = self.t
        t.withdraw("B")
        self.assertEqual(t.arena_pairs(["A", "B", "C"]), [("A", "C")])
        t.sign_up("B", "B", 1500)
        self.assertEqual(t.arena_pairs(["B", "D"]), [("B", "D")])
        self.assertEqual(len(t.entrants), 4)

    def test_table_and_the_end(self):
        t = self.t
        t.arena_record(1, "A", "B", "A", (2, 0))
        t.arena_record(2, "A", "C", "A", (2, 1))
        t.arena_record(3, "C", "B", "C", (2, 0))
        t.arena_record(4, "B", "C", None)                        # (a cancelled set: no point)
        t.arena_record(3, "C", "B", "C", (2, 0))                 # (told twice: once)
        tb = t.arena_table()
        self.assertEqual([(pl, t.entrants[i]["name"], r["w"], r["l"]) for pl, i, r in tb],
                         [(1, "A", 2, 0), (2, "C", 1, 1), (3, "D", 0, 0), (4, "B", 0, 2)])
        self.assertIsNone(t.champion())
        t.arena_finish()
        self.assertEqual((t.state, t.entrants[t.champion()]["name"]), ("done", "A"))
        self.assertEqual([(pl, t.entrants[i]["name"]) for pl, i in t.standings()], [(1, "A"), (2, "C"), (4, "B")])

    def test_same_numbers_share_the_place(self):
        t = self.t
        t.arena_record(1, "A", "B", "A")
        t.arena_record(2, "C", "D", "C")
        self.assertEqual([pl for pl, _, _ in t.arena_table()], [1, 1, 3, 3])

    def test_saved_and_loaded(self):
        t = self.t
        t.arena_record(1, "A", "B", "A", (2, 0))
        u = T.Tournament.from_dict(json.loads(json.dumps(t.to_dict())), now=lambda: self.clock[0])
        self.assertTrue(u.is_arena())
        self.assertEqual((u.arena_left(), u.arena_row("A")["w"], u.state), (3 * 3600, 1, "running"))

    def test_the_organizer_takes_a_player_out(self):
        t = self.t
        t.dq(t.find("D"))
        self.assertEqual(t.arena_pairs(["C", "D"]), [])
        self.assertNotIn("D", [t.entrants[i]["name"] for _, i, _ in t.arena_table()])
        with self.assertRaises(T.Error):
            t.sign_up("D", "D", 1500)


if __name__ == "__main__":
    unittest.main()
