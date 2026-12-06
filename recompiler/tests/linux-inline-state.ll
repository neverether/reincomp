; Two stand-in lifted functions for recompiler/tests/linux-inline-state.sh:
; 0x1000 calls 0x2000 the way the lifter emits a BL (x30 = 0x1004), and
; 0x2000 stores X0 at the address in X1, doubles X0 and returns to X30.
declare ptr @__bunker_guest_call(ptr, i64, ptr, i64, i64, ptr)
declare ptr @__remill_write_memory_64(ptr, i64, i64)
declare i64 @test_before_call(ptr)
declare void @test_after_call(ptr)
declare i64 @test_store_address(ptr)
declare i64 @test_store_value(ptr)
declare void @test_return(ptr)

define ptr @sub_1000(ptr %state, i64 %pc, ptr %memory) {
entry:
  %sp = call i64 @test_before_call(ptr %state)
  %m = call ptr @__bunker_guest_call(ptr %state, i64 8192, ptr %memory, i64 4100, i64 %sp, ptr @sub_2000)
  call void @test_after_call(ptr %state)
  ret ptr %m
}

define ptr @sub_2000(ptr %state, i64 %pc, ptr %memory) {
entry:
  %address = call i64 @test_store_address(ptr %state)
  %value = call i64 @test_store_value(ptr %state)
  %m = call ptr @__remill_write_memory_64(ptr %memory, i64 %address, i64 %value)
  call void @test_return(ptr %state)
  ret ptr %m
}
