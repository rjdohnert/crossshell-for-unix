10 PRINT "=== Testing cbasic v5.0 Typing Engine & Features ==="
20 PRINT ""
30 PRINT "--- 1. Testing Exact 64-Bit Integers & Bitwise Logic ---"
40 mask1& = &H7FFFFFFFFFFFFFFF
50 mask2& = &H0000FFFF00000000
60 res& = mask1& AND mask2&
70 PRINT "64-bit AND result: "; res&
80 IF res& = &H0000FFFF00000000 THEN PRINT "64-bit exact bitwise: SUCCESS" ELSE PRINT "64-bit exact bitwise: FAILED"
90 a% = 1000 : b% = 300
100 q% = a% \ b% : r% = a% MOD b%
110 PRINT "Integer div: 1000 \ 300 = "; q%; " MOD = "; r%
120 IF q% = 3 AND r% = 100 THEN PRINT "Integer div/mod: SUCCESS" ELSE PRINT "Integer div/mod: FAILED"
130 PRINT ""
140 PRINT "--- 2. Testing Boolean Values ---"
150 t = TRUE : f = FALSE
160 PRINT "t="; t; " f="; f
170 IF t THEN PRINT "TRUE evaluates true: SUCCESS" ELSE PRINT "FAILED"
180 IF NOT f THEN PRINT "NOT FALSE evaluates true: SUCCESS" ELSE PRINT "FAILED"
190 PRINT ""
200 PRINT "--- 3. Testing Binary File I/O & Byte Buffers ---"
210 OPEN "test_binary.dat" FOR BINARY AS #1
220 origHex$ = "4D5A9000030000000400"
230 bWrite = HEX_TO_BYTES(origHex$)
240 PRINT "Original buffer: "; bWrite
250 PUT_BYTES 1, bWrite
260 CLOSE #1
270 OPEN "test_binary.dat" FOR BINARY AS #2
280 bRead = GET_BYTES(2, 10)
290 CLOSE #2
300 PRINT "Read buffer: "; bRead
310 hexRead$ = BYTES_TO_HEX$(bRead)
320 PRINT "Hex string: "; hexRead$
330 IF hexRead$ = origHex$ THEN PRINT "Binary write/read roundtrip: SUCCESS" ELSE PRINT "Binary roundtrip: FAILED"
340 b0 = GET_BYTE(bRead, 0) : b1 = GET_BYTE(bRead, 1)
350 PRINT "Magic bytes: "; CHR$(b0); CHR$(b1); " ("; b0; ", "; b1; ")"
360 IF b0 = 77 AND b1 = 90 THEN PRINT "PE Magic MZ: SUCCESS" ELSE PRINT "PE Magic: FAILED"
370 PRINT ""
380 PRINT "--- 4. Testing Windows Registry Integration ---"
390 os$ = REG_GET$("HKLM", "SOFTWARE\Microsoft\Windows NT\CurrentVersion", "ProductName")
400 PRINT "Windows ProductName: ["; os$; "]"
410 PRINT ""
420 PRINT "--- 5. Testing UTF-8 Multi-lingual Output ---"
430 PRINT "Hello UTF-8: こんにちは世界 🚀 Привет мир! Grüß Gott"
440 PRINT ""
450 PRINT "=== All v5.0 Tests Completed Successfully ==="
