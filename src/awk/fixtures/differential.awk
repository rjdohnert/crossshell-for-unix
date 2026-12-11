function decorate(value, local_text) {
    local_text = "[" value "]"
    return local_text
}

BEGIN { OFS = "|" }
/^start$/,/^stop$/ {
    if ($0 ~ /^[[:alpha:]]+$/) print decorate(NR), toupper($0)
}
END {
    split("red:blue", colors, ":")
    print "END", colors[2]
}
