from collections import Counter
from pathlib import Path
import sys
root = Path(__file__).parent
rows = []
for name in ('random-before.txt', 'random-after.txt'):
    rows.append([(int(a), int(b), float(c)) for a, b, c in
                 (line.split() for line in (root/name).read_text().splitlines())])
if len(rows[0]) != len(rows[1]):
    sys.exit('different number of cases')
transitions = Counter()
errors = []
max_time_difference = 0.0
for old, new in zip(*rows):
    oi, os, ot = old
    ni, ns, nt = new
    if oi != ni:
        sys.exit('case order differs')
    transitions[(os, ns)] += 1
    # Enum: Invalid=0, Miss=1, Hit=2, Indeterminate=3.
    if (os, ns) in {(2,1), (1,2)} or ns == 0:
        errors.append((oi, os, ns, ot, nt))
    if os == ns == 2:
        max_time_difference = max(max_time_difference, abs(ot-nt))
print('seed=965284 cases=', len(rows[0]), 'transitions=', sorted(transitions.items()),
      'old_hit_new_miss_or_old_miss_new_hit_or_invalid=', len(errors),
      'max_hit_time_difference=', max_time_difference, sep='')
for e in errors[:5]:
    print('unexpected', e)
sys.exit(bool(errors))
