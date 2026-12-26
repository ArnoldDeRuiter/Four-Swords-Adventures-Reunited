#!/usr/bin/env python3
# Checks that no write to the graphics pipe stores floats into its buffer, which can end at any byte: aligned.py <app.elf>
import re, subprocess, sys
text = subprocess.run(['/opt/devkitpro/devkitPPC/bin/powerpc-eabi-objdump', '-d', '-M', '750cl', '--no-show-raw-insn', '-j', '.text', sys.argv[1]], capture_output=True, text=True).stdout
pipes = bad = 0; inside = False
for line in text.splitlines():
    if m := re.match(r'^[0-9a-f]+ <(.+)>:', line): inside = m[1].startswith('pipe_'); pipes += inside
    elif inside and re.search(r'\t(stfs|stfd|psq_st)', line) and not line.rstrip().split('(')[-1].startswith(('r1)', '1)', 'r1),')): bad += 1; print(line)
print(pipes, 'writes to the pipe,', bad, 'unsafe')
sys.exit(bool(bad) or not pipes)
