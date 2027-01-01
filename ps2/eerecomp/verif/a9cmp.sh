#!/bin/zsh
# a9cmp.sh <elf> <out>: all captures in the processor model, 9 at once
cd $HOME/Documents/Projects/sm2-vita/ps2/eerecomp/caps
cat allcaps.txt | xargs -P 9 -n 8 sh -c '$HOME/Documents/Projects/sm2-vita/.venv/bin/python -I ../a9ee.py '$1' "$@" > '$2'.$$ 2>&1' x; cat $2.[0-9]* > $2; rm $2.[0-9]*
