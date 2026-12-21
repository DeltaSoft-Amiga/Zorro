/* free memory with and without Zorro, and for a Workbench drawer */
call addlib('rexxsupport.library', 0, -30, 0)
options results
a = storage()
address ZORRO 'QUIT'
call delay(150)
b = storage()
say 'Zorro (desktop + window on C, icon theme):' (b - a) % 1024 'KB'
address WORKBENCH
c = storage()
'WINDOW "RAM:bench/icons100" OPEN'
d = storage()
say 'Workbench window on icons100:' (c - d) % 1024 'KB'
'WINDOW "RAM:bench/icons100" CLOSE'
address command 'Run >NIL: SYS:Utilities/Zorro DESKTOP'
call delay(250)
e = storage()
address command 'Run >NIL: SYS:Utilities/Zorro RAM:bench/icons100'
call delay(400)
f = storage()
say 'Zorro desktop alone:' (b - e) % 1024 'KB,  its window on icons100:' (e - f) % 1024 'KB'
