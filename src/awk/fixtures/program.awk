BEGIN { print "loaded" }
$2 >= 5 { print $1 "=" $2 }
END { print NR }
