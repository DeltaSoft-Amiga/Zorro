/* Zorro vs Workbench: seconds to open a drawer, 3 runs each.
   shown = the command returned; done = background work finished too
   (Workbench: it answers the next command; Zorro: BUSY says 0) */
call addlib('rexxsupport.library', 0, -30, 0)
options results
dirs = 'plain500 icons100 C Prefs'
do d = 1 to words(dirs)
  dir = 'RAM:bench/' || word(dirs, d)
  wbi = ''; wbl = ''; zi = ''; zl = ''
  do r = 1 to 3
    address WORKBENCH
    call time('R')
    'WINDOW "' || dir || '" OPEN'
    'GETATTR APPLICATION.VERSION'
    wbi = wbi time('E')
    'WINDOW "' || dir || '" CLOSE'
    call time('R')
    'WINDOW "' || dir || '_L" OPEN'
    'GETATTR APPLICATION.VERSION'
    wbl = wbl time('E')
    'WINDOW "' || dir || '_L" CLOSE'
    address ZORRO
    'CMD VIEWICONS'
    'GO RAM:'
    call waitidle
    call time('R')
    'GO "' || dir || '"'
    s = time('E')
    call waitidle
    zi = zi s'/'time('E')
    'CMD VIEWLIST'
    'GO RAM:'
    call waitidle
    call time('R')
    'GO "' || dir || '"'
    s = time('E')
    call waitidle
    zl = zl s'/'time('E')
  end
  say left(word(dirs, d), 9) '| WB icons' wbi '| WB list' wbl '| Zorro icons' zi '| Zorro list' zl
end
exit

waitidle:
  do forever
    'BUSY'
    if result = 0 then return
    call delay(1)
  end
