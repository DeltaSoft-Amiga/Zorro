/* make test drawers in RAM: */
address command
'MakeDir RAM:bench RAM:bench/plain500 RAM:bench/icons100'
do i = 1 to 500
  f = 'RAM:bench/plain500/file' || right(i, 3, '0') || '.txt'
  call open('o', f, 'W'); call writeln('o', 'test file' i); call close('o')
end
do i = 1 to 100
  f = 'RAM:bench/icons100/doc' || right(i, 3, '0') || '.txt'
  call open('o', f, 'W'); call writeln('o', 'test file' i); call close('o')
  'Copy >NIL: ENVARC:Sys/def_ascii.info' f || '.info'
end
say 'made'
