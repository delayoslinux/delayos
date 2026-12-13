#!/bin/bash
# delay-autoinstall's region rules against the prepared disk and tampered copies (no changes to the disk)
T=/usr/local/bin/delay-autoinstall
P=/tmp/stg/delayos-autoinstall.conf
python3 -m py_compile $T && echo "py_compile delay-autoinstall: ok"
python3 -c 'import ast,sys; ast.parse(open("/usr/lib/delayos/autoinstall/delay-autoinstall-ui").read())' && echo "parse delay-autoinstall-ui: ok"
bash -n /usr/local/bin/delay-deploy && echo "bash -n delay-deploy: ok"
echo "--- real disk";            python3 $T check $P /tmp/table.json /dev/sda4
t() { echo "--- $1"; python3 -c "$2" > /tmp/t.json </dev/null; sed "$3" $P > /tmp/p.conf; python3 $T check /tmp/p.conf /tmp/t.json /dev/sda4; }
id='import json,sys; t=json.load(open("/tmp/table.json")); pt=t["partitiontable"]'
t "wrong disk GUID"          "$id; pt['id']='00000000-0000-0000-0000-000000000000'; print(json.dumps(t))" ''
t "wrong staging PARTUUID"   "$id; print(json.dumps(t))" 's/^STAGING_PARTUUID=.*/STAGING_PARTUUID=11111111-2222-3333-4444-555555555555/'
t "staging moved"            "$id; print(json.dumps(t))" 's/^STAGING_OFFSET=\(.*\)/STAGING_OFFSET=1\1/'
t "partition inside the gap" "$id; ps=pt['partitions']; c=[p for p in ps if p['node']=='/dev/sda3'][0]; ps.append(dict(node='/dev/sda9', start=c['start']+c['size']+2048, size=2048*1024, type='EBD0A0A2-B9E5-4433-87C0-68B6B72699C7', uuid='x')); print(json.dumps(t))" ''
t "C: grew (gap smaller)"    "$id; c=[p for p in pt['partitions'] if p['node']=='/dev/sda3'][0]; c['size']+=2048*1024*5; print(json.dumps(t))" ''
t "MBR disk"                 "$id; pt['label']='dos'; print(json.dumps(t))" ''
t "gap too small for plan"   "$id; print(json.dumps(t))" 's/^ROOT_MIN_BYTES=.*/ROOT_MIN_BYTES=999999999999/'
t "root end mismatch"        "$id; print(json.dumps(t))" 's/^ROOT_END=\(.*\)/ROOT_END=1\1/'
