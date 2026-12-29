cd /home/claude/comp; mkdir -p b; for f in $(ls silesia); do s=silesia/$f; g=$(gzip -9 -c $s|wc -c); b=$(bzip2 -9 -c $s|wc -c); x=$(xz -9e -c $s|wc -c); z=$(zstd --ultra -22 --long=27 -T1 -c $s 2>/dev/null|wc -c)
rm -f b/*; rar a -m5 -md128m -idq b/r.rar $s; for o in 6 16; do 7z a -m0=ppmd:mem=1024m:o=$o b/p$o.7z $s >/dev/null; done; p=$(stat -c %s b/p6.7z b/p16.7z|sort -n|head -1)
zq=NA; command -v zpaq >/dev/null && { zpaq a b/q.zpaq $s -m5 -t1 >/dev/null 2>&1; zq=$(stat -c %s b/q.zpaq); }
echo "$f $g $b $x $z $(stat -c %s b/r.rar) $p $zq" >> base.res; done
