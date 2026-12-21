/* copies for list view, then save each drawer's view (show all files) */
address command
'Copy SYS:C RAM:bench/C QUIET'
'Copy SYS:Prefs RAM:bench/Prefs QUIET'
'Delete RAM:bench/Prefs/Env-Archive ALL QUIET FORCE'
do i = 1 to 4
  d = word('plain500 icons100 C Prefs', i)
  'Copy RAM:bench/' || d 'RAM:bench/' || d || '_L ALL QUIET'
end
address WORKBENCH
do i = 1 to 8
  d = 'RAM:bench/' || word('plain500 icons100 C Prefs plain500_L icons100_L C_L Prefs_L', i)
  'WINDOW "' || d || '" OPEN'
  'MENU WINDOW "' || d || '" INVOKE WINDOW.SHOW.ALLFILES'
  if i > 4 then 'MENU WINDOW "' || d || '" INVOKE WINDOW.VIEWBY.NAME'
  'MENU WINDOW "' || d || '" INVOKE WINDOW.SNAPSHOT.WINDOW'
  r = rc
  'MENU WINDOW "' || d || '" INVOKE WINDOW.SNAPSHOT.ALL'
  say d 'snap' r rc
  'WINDOW "' || d || '" CLOSE'
end
