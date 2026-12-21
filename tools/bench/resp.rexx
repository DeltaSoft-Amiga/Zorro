/* how fast Zorro answers while it loads icons in the background */
options results
address ZORRO
'CMD VIEWICONS'
'GO RAM:bench/icons100'
worst = 0; n = 0
do until result = 0
  call time('R')
  'COUNT'
  t = time('E'); if t > worst then worst = t
  n = n + 1
  'BUSY'
end
say n 'commands answered while busy, slowest' worst 's'
