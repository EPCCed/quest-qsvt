"""Independent interpolation workload values checked with Wolfram 15.0.1."""
from decimal import Decimal as D, localcontext
import unittest

from approximation_accuracy import target


class InterpolationReferences(unittest.TestCase):
    def test_explicit_mapped_point_targets(self):
        case = {"standard_map": {"center": "4", "radius": "2"}}
        with localcontext() as context:
            context.prec = 60
            self.assertEqual(target(case, "absolute", D(3)), (D("0.5"), D(0)))
            expected = D("1.62943050140888750631667116357467472471164939417235982399827483532794")
            self.assertLess(abs(target(case, "cosine_sum64", D(4))[0] - expected), D("1e-58"))
            expected = D("0.92237410266766915760332815977183474098583374910298255563268844650924")
            self.assertLess(abs(target(case, "cosine_sum64", D(5))[0] - expected), D("1e-58"))
            expected = D("0.99932929973906704379224334434172496200533985289440964800780689645668")
            self.assertLess(abs(target(case, "tanh16", D("4.5"))[0] - expected), D("1e-58"))
            self.assertEqual(target(case, "tanh16", D(4))[0], 0)
            self.assertEqual(target(case, "tanh16", D("3.5"))[0], -target(case, "tanh16", D("4.5"))[0])


if __name__ == "__main__":
    unittest.main()
