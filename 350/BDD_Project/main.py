# Step 0: install pyeda success!
from pyeda.inter import bddvars
from pyeda.boolalg.bdd import BDDZERO, BinaryDecisionDiagram
from collections import abc  # required to solve error from pyeda not importing this, used in bddvars

# VARIABLE SETUP:
x = bddvars('x', 5)  # N bits for an edge
y = bddvars('y', 5)  # like scratch space for edges
z = bddvars('z', 5)  # for composing results

# CUBE GENERATOR: function to generate the AND of literals to match bits
# for example: 5 becomes 101, or x1 AND (NOT x2) AND x3
def cube(i, vs):
    """AND of literals: vs matches the binary encoding of i"""

    f = None
    for b, v in enumerate(vs):
        lit = None

        # if the bit is one, use v
        if (i >> b) & 1:
            lit = v
        # else the bit is zero, so use negation of v
        else:
            lit = ~v

        # set f to lit if it hasn't been set yet
        if f is None:
            f = lit
        # set f to the AND of f and the new lit
        else:
            f = f & lit

    return f

# ENCODING NODES INTO BDD: build a BDD from the OR of all cubes of all items/nodes
def encode_set(items, vs):
    """BDD for a set of nodes = OR of their cubes"""

    f = BDDZERO  # blank bdd
    for i in items:
        f = f | cube(i, vs)

    return f

# ASSIGNING A NODE: assign a node into a BDD
def assign(i, vs):
    return {v: (i >> b) & 1 for b, v in enumerate(vs)}   # similar to how cube() works

# STEP 3.1: Build EVEN, PRIME, and RR

# encode even and prime sets by known items and using x bddvars
EVEN = encode_set(range(0, 32, 2), x)
PRIME = encode_set([3,5,7,11,13,17,19,23,29,31], x)

# create RR (bdd, graph) over x and y over R (set of edges)
RR = BDDZERO
for i in range(32):
    for j in {(i+3) % 32, (i+8) % 32}:  # set of edges R
        RR = RR | (cube(i, x) & cube(j, y))

# Test (assert) the BDD's, using the same numbers in the hw instructions
print("Step 3.1: Test EVEN, PRIME, and RR")
assert EVEN.restrict(assign(14, x)).is_one() == True
print("  EVEN(14) == true passed!")
assert EVEN.restrict(assign(13, x)).is_one() == False
print("  EVEN(13) == false passed!")
assert PRIME.restrict(assign(7, x)).is_one() == True
print("  PRIME(7) == true passed!")
assert PRIME.restrict(assign(2, x)).is_zero() == True
print("  PRIME(2) == false passed!")
assert RR.restrict({**assign(27, x), **assign(3, y)}).is_one() == True
print("  RR(27, 3) == true passed!")
assert RR.restrict({**assign(16, x), **assign(20, y)}).is_one() == False
print("  RR(16, 20) == false passed!")

# STEP 3.2: Build RR2 (2-setp reachability)

# replace variable names and set to temp bdd's
RR_xz = RR.compose({y[i]: z[i] for i in range(5)})  # x, y -> z
RR_zy = RR.compose({x[i]: z[i] for i in range(5)})  # x -> z, y

# join on z
RR_xzy = RR_xz & RR_zy

# create RR2 by smoothing over z
RR2 = RR_xzy.smoothing(z)

# Test (assert) RR2 given the sample tests from the hw
print("\nStep 3.2: Test RR2 (2-Step-Reachability)")
assert RR2.restrict({**assign(27, x), **assign(6, y)}).is_one() == True
print("  RR2(27, 6) == true passed!")
assert RR2.restrict({**assign(27, x), **assign(9, y)}).is_one() == False
print("  RR2(27, 9) == true passed!")

# STEP 3.3: Transitive Closure RR2*; like RR2, but for any number of steps reachability

# Custom function to compose and smooth in the same go, like we did for 3.2 but abstracted
def compose_rel(A: BinaryDecisionDiagram, B: BinaryDecisionDiagram):
    """Compute 2-step reachability between A and B"""

    # same exact logic as before, just compressed into one statement
    return (
        A.compose({y[i]: z[i] for i in range(5)})  # x, y -> z
        &                                           # join on z
        B.compose({x[i]: z[i] for i in range(5)})  # x -> z, y
    ).smoothing(z)

H = RR2     # start with our 2-step reachability, already even steps
H_next = H

# i would use a do-while here but python doesn't have a do-while loop???? crazy
while True:
    # compute the next even steps
    H_next = H | compose_rel(H, RR2)

    # nothing changed, stop
    if H_next == H:
        break

    # update our H
    H = H_next

RR2star = H  # set our RR2* bdd to the result after the loop finished

# Some tests to show I did it right

print("\nStep 3.3: RR2*, all even-step reachability")

# sanity tests
assert (RR2 & ~RR2star).is_zero() == True  # Superset of RR2, Claude's suggestion
print("  RR2 AND NOT RR2* == true passed!")
assert (compose_rel(RR2star, RR2) & ~RR2star).is_zero() == True  # Closed under composition, fixed-point property, Claude's suggestion
print("  compose_rel(RR2*, RR2) adds nothing passed!")

# specific pairs (from Claude)
assert RR2star.restrict({**assign(27, x), **assign(6, y)}).is_one() == True  # from RR2, shows it still holds that pair
print("  RR2*(27, 6) == true passed!")
assert RR2star.restrict({**assign(27, x), **assign(9, y)}).is_one() == True  # 27+46 ≡ 9 mod 32
print("  RR2*(27, 9) == true passed!")
assert RR2star.restrict({**assign(0, x), **assign(0, y)}).is_one() == True
print("  RR2*(0, 0) == true passed!")

# STEP 3.4
EVEN_y = EVEN.compose({x[i]: y[i] for i in range(5)})
reaches_even = (EVEN_y & RR2star).smoothing(y)
counterexamples = PRIME & ~reaches_even
print("\n3.4: forall u. PRIME(u) -> exists v. (EVEN(v) & RR2star(u,v))")
print("  StatementA:", counterexamples.smoothing(x).is_zero())