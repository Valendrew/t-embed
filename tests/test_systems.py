import unittest
from systems.collector import rates


class Collector(unittest.TestCase):
    def test_intervals(self):
        before = (1, 200, 100, {'lan': (0, 100)})
        after = (3, 300, 175, {'lan': (4096, 0), 'new': (999999, 0)})
        self.assertEqual(rates(before, after), (25, 2, 0))
        self.assertEqual(rates(before, (3, 200, 100, {})), (-1, -1, -1))
