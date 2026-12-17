import subprocess, sys
cases = [l.rstrip('\n') for l in open(sys.argv[1]) if l.strip()]
out = subprocess.run(['node', sys.argv[2]], input='\n'.join(cases)+'\n', capture_output=True, text=True).stdout.splitlines()
bad = 0
for expr, got in zip(cases, out):
    try:
        exp = 'S ' + str(eval(expr))
    except Exception as e:
        exp = 'F'
    ok = got == exp or (exp == 'F' and got.startswith('F '))
    if not ok:
        bad += 1
        print('MISMATCH %-45r python=%r  ours=%r' % (expr, exp, got))
print('%d/%d cases match' % (len(cases) - bad, len(cases)))
sys.exit(1 if bad else 0)
