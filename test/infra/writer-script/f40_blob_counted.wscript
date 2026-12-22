anvil-writer-script 1
dialect AML
statement "a" NULL
blob_counted "png" "a`b"
statement "b" NULL
blob_counted NULL "x\x00y"
statement "c" NULL
blob_counted "t" ""
finish
