import unittest
from continuity_check import check, PROTECTED

class Continuity(unittest.TestCase):
    def test_compaction(self):
        state = dict.fromkeys(PROTECTED, "keep")
        self.assertEqual(check(dict(state, notes="temporary"), state), [])
        for field in PROTECTED:
            reduced = state.copy()
            del reduced[field]
            self.assertEqual(check(state, reduced), [field])
            self.assertEqual(check(state, dict(state, **{field: "altered"})), [field])
        self.assertEqual(check(dict(state, authority=True), dict(state, authority=1)), ["authority"])
