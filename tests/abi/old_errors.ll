; ModuleID = 'dusk'
target triple = "x86_64-pc-linux-gnu"

%Future$int32 = type { ptr, i64 }
%Channel$int64 = type { ptr }
%Future$int64 = type { ptr, i64 }

@.str.0 = private unnamed_addr constant [17 x i8] c"an awaited error\00"
@.str.1 = private unnamed_addr constant [1 x i8] c"\00"
@.str.2 = private unnamed_addr constant [5 x i8] c"true\00"
@.str.3 = private unnamed_addr constant [6 x i8] c"false\00"
@async.taken.framesize = constant i64 144
@.str.4 = private unnamed_addr constant [15 x i8] c"a polled error\00"
@.str.5 = private unnamed_addr constant [14 x i8] c"a timed error\00"
@.str.6 = private unnamed_addr constant [31 x i8] c"the event loop could not start\00"
@.str.7 = private unnamed_addr constant [16 x i8] c"await timed out\00"
@.str.8 = private unnamed_addr constant [18 x i8] c"future is pending\00"
@.str.9 = private unnamed_addr constant [25 x i8] c"future already completed\00"
@.loc.0 = private unnamed_addr constant [32 x i8] c"./lib/std/async/future.dusk:113\00"
@.loc.1 = private unnamed_addr constant [32 x i8] c"./lib/std/async/future.dusk:114\00"
@.loc.2 = private unnamed_addr constant [32 x i8] c"./lib/std/async/future.dusk:131\00"
@.loc.3 = private unnamed_addr constant [32 x i8] c"./lib/std/async/future.dusk:132\00"
@.loc.4 = private unnamed_addr constant [32 x i8] c"./lib/std/async/future.dusk:150\00"
@.loc.5 = private unnamed_addr constant [32 x i8] c"./lib/std/async/future.dusk:151\00"
@.loc.6 = private unnamed_addr constant [31 x i8] c"./lib/std/async/future.dusk:91\00"
@.loc.7 = private unnamed_addr constant [31 x i8] c"./lib/std/async/future.dusk:92\00"

declare void @cool_print_i64(i64)
declare void @cool_println_i64(i64)
declare void @cool_print_f64(double)
declare void @cool_println_f64(double)
declare void @cool_print_cstr(ptr)
declare void @cool_println_cstr(ptr)
declare void @cool_eprint_i64(i64)
declare void @cool_eprint_f64(double)
declare void @cool_eprint_cstr(ptr)
declare void @cool_print_bytes(ptr, i64)
declare void @cool_eprint_bytes(ptr, i64)
declare ptr @cool_alloc(i64)
declare void @cool_free(ptr)
declare ptr @cool_gen_alloc(i64)
declare void @cool_gen_free(ptr)
declare void @cool_gen_fault_at(ptr)
declare void @cool_null_fault_at(ptr)
declare void @cool_bounds_fault_at(ptr)
declare void @cool_shift_fault_at(ptr)
declare i64 @cool_pow_i64(i64, i64)
declare double @llvm.pow.f64(double, double)
declare float @llvm.pow.f32(float, float)
declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
declare i64 @strlen(ptr)
declare i64 @cool_str_eq(ptr, ptr)
declare ptr @cool_str_concat(ptr, ptr)
declare ptr @cool_debug_alloc(i64)
declare void @cool_debug_free(ptr)
declare i64 @cool_debug_leaks()
declare i64 @cool_debug_double_frees()
declare ptr @cool_thread_spawn(ptr, ptr)
declare i64 @cool_thread_join(ptr, i64)
declare i64 @cool_pool_submit(ptr, ptr)
declare ptr @cool_alloc_env(i64)
declare ptr @cool_task_new(ptr, i64, i64)
declare ptr @cool_task_frame(ptr)
declare void @cool_task_start(ptr)
declare void @cool_task_await(ptr, ptr, i64)
declare void @cool_task_return(ptr, ptr, i64)
declare ptr @cool_task_env_alloc(ptr, i64)
declare void @cool_future_take(ptr, i64, ptr, ptr)
declare void @cool_loop_run(ptr, i64, ptr, i64)
declare void @cool_task_state_fault()
declare void @cool_gc_anchor(ptr)
declare ptr @cool_collect_alloc(i64)
declare void @cool_gc_collect()
declare i64 @cool_gc_live_blocks()
declare i64 @cool_gc_live_bytes()
declare i64 @cool_gc_collections()
declare void @cool_gc_add_region(ptr, i64)
declare void @cool_gc_del_region(ptr)
declare ptr @cool_read_file(ptr)
declare i64 @cool_write_file(ptr, ptr)
declare ptr @cool_read_line()
declare ptr @cool_read_all()
declare double @cool_parse_float(ptr, ptr)
declare ptr @cool_chan_new(i64, i64)
declare i64 @cool_chan_send(ptr, ptr)
declare i64 @cool_chan_recv(ptr, ptr)
declare i64 @cool_chan_try_send(ptr, ptr)
declare i64 @cool_chan_try_recv(ptr, ptr)
declare i64 @cool_chan_recv_timeout(ptr, ptr, i64)
declare ptr @cool_chan_recv_future(ptr, i64)
declare void @cool_chan_close(ptr)
declare void @cool_chan_free(ptr)
declare ptr @cool_future_new(i64)
declare i64 @cool_future_gen(ptr)
declare i64 @cool_future_complete_w(ptr, i64, ptr, ptr, i64)
declare i64 @cool_future_try_w(ptr, i64, ptr, ptr, i64)
declare void @cool_future_wait_w(ptr, i64, ptr, ptr, i64)
declare i64 @cool_future_await_ms_w(ptr, i64, i64, ptr, ptr, i64)
declare void @cool_future_release(ptr, i64)
declare i64 @cool_loop_init()
declare void @cool_loop_free()
declare void @cool_gen_free_at(ptr, ptr)

define internal void @async.taken.poll.d(ptr %frame) nobuiltin {
entry:
  %t0 = getelementptr i8, ptr %frame, i64 8
  %t1 = getelementptr i8, ptr %frame, i64 16
  %t2 = getelementptr i8, ptr %frame, i64 24
  %t4 = getelementptr i8, ptr %frame, i64 32
  %t7 = getelementptr i8, ptr %frame, i64 48
  %t14 = getelementptr i8, ptr %frame, i64 56
  %t15 = getelementptr i8, ptr %frame, i64 64
  %t17 = getelementptr i8, ptr %frame, i64 72
  %t19 = getelementptr i8, ptr %frame, i64 80
  %t26 = getelementptr i8, ptr %frame, i64 88
  %t29 = getelementptr i8, ptr %frame, i64 104
  %t36 = getelementptr i8, ptr %frame, i64 112
  %t37 = getelementptr i8, ptr %frame, i64 120
  %t39 = getelementptr i8, ptr %frame, i64 128
  %t41 = getelementptr i8, ptr %frame, i64 136
  %t47 = load i64, ptr %frame
  switch i64 %t47, label %badstate [ i64 0, label %start i64 1, label %resume.1 i64 2, label %resume.2 ]
badstate:
  call void @cool_task_state_fault()
  unreachable
start:
  %t3 = call %Future$int64 @future_new$int64.d()
  store %Future$int64 %t3, ptr %t4
  %t5 = load %Future$int64, ptr %t4
  %t6 = call ptr @complete$int64.d(%Future$int64 %t5, i64 4, ptr @.str.0)
  store ptr %t6, ptr %t7
  %t8 = load ptr, ptr %t7
  %t9 = load %Future$int64, ptr %t4
  %t10 = extractvalue %Future$int64 %t9, 0
  %t11 = extractvalue %Future$int64 %t9, 1
  store ptr %t10, ptr %t0
  store i64 %t11, ptr %t1
  store i64 1, ptr %frame
  call void @cool_task_await(ptr %frame, ptr %t10, i64 %t11)
  ret void
resume.1:
  %t12 = load ptr, ptr %t0
  %t13 = load i64, ptr %t1
  call void @cool_future_take(ptr %t12, i64 %t13, ptr %t14, ptr %t15)
  %t16 = load i64, ptr %t14
  store i64 %t16, ptr %t17
  %t18 = load ptr, ptr %t15
  store ptr %t18, ptr %t19
  %t20 = load i64, ptr %t17
  call void @cool_println_i64(i64 %t20)
  %t21 = load ptr, ptr %t19
  %t22 = icmp eq ptr %t21, null
  %t23 = select i1 %t22, ptr @.str.1, ptr %t21
  call void @cool_println_cstr(ptr %t23)
  %t24 = load ptr, ptr %t19
  %t25 = call %Future$int64 @future_new$int64.d()
  store %Future$int64 %t25, ptr %t26
  %t27 = load %Future$int64, ptr %t26
  %t28 = call ptr @complete$int64.d(%Future$int64 %t27, i64 5, ptr null)
  store ptr %t28, ptr %t29
  %t30 = load ptr, ptr %t29
  %t31 = load %Future$int64, ptr %t26
  %t32 = extractvalue %Future$int64 %t31, 0
  %t33 = extractvalue %Future$int64 %t31, 1
  store ptr %t32, ptr %t0
  store i64 %t33, ptr %t1
  store i64 2, ptr %frame
  call void @cool_task_await(ptr %frame, ptr %t32, i64 %t33)
  ret void
resume.2:
  %t34 = load ptr, ptr %t0
  %t35 = load i64, ptr %t1
  call void @cool_future_take(ptr %t34, i64 %t35, ptr %t36, ptr %t37)
  %t38 = load i64, ptr %t36
  store i64 %t38, ptr %t39
  %t40 = load ptr, ptr %t37
  store ptr %t40, ptr %t41
  %t42 = load i64, ptr %t39
  call void @cool_println_i64(i64 %t42)
  %t43 = load ptr, ptr %t41
  %t44 = icmp ne ptr %t43, null
  %t45 = select i1 %t44, ptr @.str.2, ptr @.str.3
  call void @cool_println_cstr(ptr %t45)
  %t46 = trunc i64 0 to i32
  store i32 %t46, ptr %t2
  call void @cool_task_return(ptr %frame, ptr %t2, i64 4)
  ret void
}

define i32 @main() nobuiltin {
entry:
  %t0 = alloca i8
  %t2 = alloca ptr
  %t5 = alloca %Future$int64
  %t8 = alloca ptr
  %t13 = alloca i64
  %t15 = alloca ptr
  %t22 = alloca %Future$int64
  %t25 = alloca ptr
  %t30 = alloca i64
  %t32 = alloca ptr
  %t39 = alloca %Channel$int64
  %t45 = alloca i64
  %t47 = alloca ptr
  %t63 = alloca i32
  %t65 = alloca i32
  call void @cool_gc_anchor(ptr %t0)
  %t1 = call ptr @loop_init.d()
  store ptr %t1, ptr %t2
  %t3 = load ptr, ptr %t2
  %t4 = call %Future$int64 @future_new$int64.d()
  store %Future$int64 %t4, ptr %t5
  %t6 = load %Future$int64, ptr %t5
  %t7 = call ptr @complete$int64.d(%Future$int64 %t6, i64 1, ptr @.str.4)
  store ptr %t7, ptr %t8
  %t9 = load ptr, ptr %t8
  %t10 = load %Future$int64, ptr %t5
  %t11 = call { i64, ptr } @try_poll$int64.d(%Future$int64 %t10)
  %t12 = extractvalue { i64, ptr } %t11, 0
  store i64 %t12, ptr %t13
  %t14 = extractvalue { i64, ptr } %t11, 1
  store ptr %t14, ptr %t15
  %t16 = load i64, ptr %t13
  call void @cool_println_i64(i64 %t16)
  %t17 = load ptr, ptr %t15
  %t18 = icmp eq ptr %t17, null
  %t19 = select i1 %t18, ptr @.str.1, ptr %t17
  call void @cool_println_cstr(ptr %t19)
  %t20 = load ptr, ptr %t15
  %t21 = call %Future$int64 @future_new$int64.d()
  store %Future$int64 %t21, ptr %t22
  %t23 = load %Future$int64, ptr %t22
  %t24 = call ptr @complete$int64.d(%Future$int64 %t23, i64 2, ptr @.str.5)
  store ptr %t24, ptr %t25
  %t26 = load ptr, ptr %t25
  %t27 = load %Future$int64, ptr %t22
  %t28 = call { i64, ptr } @await_timeout$int64.d(%Future$int64 %t27, i64 1000)
  %t29 = extractvalue { i64, ptr } %t28, 0
  store i64 %t29, ptr %t30
  %t31 = extractvalue { i64, ptr } %t28, 1
  store ptr %t31, ptr %t32
  %t33 = load i64, ptr %t30
  call void @cool_println_i64(i64 %t33)
  %t34 = load ptr, ptr %t32
  %t35 = icmp eq ptr %t34, null
  %t36 = select i1 %t35, ptr @.str.1, ptr %t34
  call void @cool_println_cstr(ptr %t36)
  %t37 = load ptr, ptr %t32
  %t38 = call %Channel$int64 @chan_new$int64.d(i64 1)
  store %Channel$int64 %t38, ptr %t39
  %t40 = load %Channel$int64, ptr %t39
  call void @chan_close$int64.d(%Channel$int64 %t40)
  %t41 = load %Channel$int64, ptr %t39
  %t42 = call %Future$int64 @chan_recv_async$int64.d(%Channel$int64 %t41)
  %t43 = call { i64, ptr } @await$int64.d(%Future$int64 %t42)
  %t44 = extractvalue { i64, ptr } %t43, 0
  store i64 %t44, ptr %t45
  %t46 = extractvalue { i64, ptr } %t43, 1
  store ptr %t46, ptr %t47
  %t48 = load i64, ptr %t45
  call void @cool_println_i64(i64 %t48)
  %t49 = load ptr, ptr %t47
  %t50 = icmp eq ptr %t49, null
  %t51 = select i1 %t50, ptr @.str.1, ptr %t49
  call void @cool_println_cstr(ptr %t51)
  %t52 = load ptr, ptr %t47
  %t53 = load %Channel$int64, ptr %t39
  call void @chan_free$int64.d(%Channel$int64 %t53)
  %t54 = load i64, ptr @async.taken.framesize
  %t55 = call ptr @cool_task_new(ptr @async.taken.poll.d, i64 %t54, i64 4)
  %t56 = call ptr @cool_task_frame(ptr %t55)
  call void @cool_task_start(ptr %t55)
  %t57 = getelementptr i8, ptr %t55, i64 -8
  %t58 = load atomic i64, ptr %t57 seq_cst, align 8
  %t59 = insertvalue %Future$int32 undef, ptr %t55, 0
  %t60 = insertvalue %Future$int32 %t59, i64 %t58, 1
  %t61 = extractvalue %Future$int32 %t60, 0
  %t62 = extractvalue %Future$int32 %t60, 1
  call void @cool_loop_run(ptr %t61, i64 %t62, ptr %t63, i64 4)
  %t64 = load i32, ptr %t63
  store i32 %t64, ptr %t65
  call void @loop_free.d()
  %t66 = load i32, ptr %t65
  ret i32 %t66
}

define internal ptr @loop_init.d() nobuiltin {
entry:
  %t0 = call i64 @cool_loop_init()
  %t1 = icmp eq i64 %t0, 1
  br i1 %t1, label %L0, label %L1
L0:
  ret ptr @.str.6
L1:
  ret ptr null
}

define internal void @loop_free.d() nobuiltin {
entry:
  call void @cool_loop_free()
  ret void
}

define internal void @chan_free$int64.d(%Channel$int64 %a0) nobuiltin {
entry:
  %t0 = alloca %Channel$int64
  store %Channel$int64 %a0, ptr %t0
  %t1 = getelementptr %Channel$int64, ptr %t0, i32 0, i32 0
  %t2 = load ptr, ptr %t1
  call void @cool_chan_free(ptr %t2)
  ret void
}

define internal { i64, ptr } @await$int64.d(%Future$int64 %a0) nobuiltin {
entry:
  %t0 = alloca %Future$int64
  %t4 = alloca ptr
  %t8 = alloca ptr
  %t20 = alloca i64
  %t24 = alloca ptr
  store %Future$int64 %a0, ptr %t0
  %t1 = getelementptr i64, ptr null, i64 1
  %t2 = ptrtoint ptr %t1 to i64
  %t3 = call ptr @cool_gen_alloc(i64 %t2)
  store ptr %t3, ptr %t4
  %t5 = getelementptr ptr, ptr null, i64 1
  %t6 = ptrtoint ptr %t5 to i64
  %t7 = call ptr @cool_gen_alloc(i64 %t6)
  store ptr %t7, ptr %t8
  %t9 = getelementptr %Future$int64, ptr %t0, i32 0, i32 0
  %t10 = load ptr, ptr %t9
  %t11 = getelementptr %Future$int64, ptr %t0, i32 0, i32 1
  %t12 = load i64, ptr %t11
  %t13 = load ptr, ptr %t4
  %t14 = load ptr, ptr %t8
  %t15 = getelementptr ptr, ptr null, i64 1
  %t16 = ptrtoint ptr %t15 to i64
  call void @cool_future_wait_w(ptr %t10, i64 %t12, ptr %t13, ptr %t14, i64 %t16)
  %t17 = load ptr, ptr %t4
  %t18 = getelementptr i64, ptr %t17, i64 0
  %t19 = load i64, ptr %t18
  store i64 %t19, ptr %t20
  %t21 = load ptr, ptr %t8
  %t22 = getelementptr ptr, ptr %t21, i64 0
  %t23 = load ptr, ptr %t22
  store ptr %t23, ptr %t24
  %t25 = load ptr, ptr %t4
  call void @cool_gen_free_at(ptr %t25, ptr @.loc.0)
  %t26 = load ptr, ptr %t8
  call void @cool_gen_free_at(ptr %t26, ptr @.loc.1)
  %t27 = load i64, ptr %t20
  %t28 = load ptr, ptr %t24
  %t29 = insertvalue { i64, ptr } undef, i64 %t27, 0
  %t30 = insertvalue { i64, ptr } %t29, ptr %t28, 1
  ret { i64, ptr } %t30
}

define internal %Future$int64 @chan_recv_async$int64.d(%Channel$int64 %a0) nobuiltin {
entry:
  %t0 = alloca %Channel$int64
  %t7 = alloca %Future$int64
  store %Channel$int64 %a0, ptr %t0
  %t1 = getelementptr %Channel$int64, ptr %t0, i32 0, i32 0
  %t2 = load ptr, ptr %t1
  %t3 = getelementptr i64, ptr null, i64 1
  %t4 = ptrtoint ptr %t3 to i64
  %t5 = call ptr @cool_chan_recv_future(ptr %t2, i64 %t4)
  %t6 = call %Future$int64 @future_wrap$int64.d(ptr %t5)
  store %Future$int64 %t6, ptr %t7
  %t8 = load %Future$int64, ptr %t7
  ret %Future$int64 %t8
}

define internal %Future$int64 @future_wrap$int64.d(ptr %a0) nobuiltin {
entry:
  %t0 = alloca ptr
  store ptr %a0, ptr %t0
  %t1 = load ptr, ptr %t0
  %t2 = insertvalue %Future$int64 undef, ptr %t1, 0
  %t3 = load ptr, ptr %t0
  %t4 = call i64 @cool_future_gen(ptr %t3)
  %t5 = insertvalue %Future$int64 %t2, i64 %t4, 1
  ret %Future$int64 %t5
}

define internal void @chan_close$int64.d(%Channel$int64 %a0) nobuiltin {
entry:
  %t0 = alloca %Channel$int64
  store %Channel$int64 %a0, ptr %t0
  %t1 = getelementptr %Channel$int64, ptr %t0, i32 0, i32 0
  %t2 = load ptr, ptr %t1
  call void @cool_chan_close(ptr %t2)
  ret void
}

define internal %Channel$int64 @chan_new$int64.d(i64 %a0) nobuiltin {
entry:
  %t0 = alloca i64
  store i64 %a0, ptr %t0
  %t1 = getelementptr i64, ptr null, i64 1
  %t2 = ptrtoint ptr %t1 to i64
  %t3 = load i64, ptr %t0
  %t4 = call ptr @cool_chan_new(i64 %t2, i64 %t3)
  %t5 = insertvalue %Channel$int64 undef, ptr %t4, 0
  ret %Channel$int64 %t5
}

define internal { i64, ptr } @await_timeout$int64.d(%Future$int64 %a0, i64 %a1) nobuiltin {
entry:
  %t0 = alloca %Future$int64
  %t1 = alloca i64
  %t5 = alloca ptr
  %t9 = alloca ptr
  %t20 = alloca i64
  %t24 = alloca i64
  %t28 = alloca ptr
  store %Future$int64 %a0, ptr %t0
  store i64 %a1, ptr %t1
  %t2 = getelementptr i64, ptr null, i64 1
  %t3 = ptrtoint ptr %t2 to i64
  %t4 = call ptr @cool_gen_alloc(i64 %t3)
  store ptr %t4, ptr %t5
  %t6 = getelementptr ptr, ptr null, i64 1
  %t7 = ptrtoint ptr %t6 to i64
  %t8 = call ptr @cool_gen_alloc(i64 %t7)
  store ptr %t8, ptr %t9
  %t10 = getelementptr %Future$int64, ptr %t0, i32 0, i32 0
  %t11 = load ptr, ptr %t10
  %t12 = getelementptr %Future$int64, ptr %t0, i32 0, i32 1
  %t13 = load i64, ptr %t12
  %t14 = load i64, ptr %t1
  %t15 = load ptr, ptr %t5
  %t16 = load ptr, ptr %t9
  %t17 = getelementptr ptr, ptr null, i64 1
  %t18 = ptrtoint ptr %t17 to i64
  %t19 = call i64 @cool_future_await_ms_w(ptr %t11, i64 %t13, i64 %t14, ptr %t15, ptr %t16, i64 %t18)
  store i64 %t19, ptr %t20
  %t21 = load ptr, ptr %t5
  %t22 = getelementptr i64, ptr %t21, i64 0
  %t23 = load i64, ptr %t22
  store i64 %t23, ptr %t24
  %t25 = load ptr, ptr %t9
  %t26 = getelementptr ptr, ptr %t25, i64 0
  %t27 = load ptr, ptr %t26
  store ptr %t27, ptr %t28
  %t29 = load ptr, ptr %t5
  call void @cool_gen_free_at(ptr %t29, ptr @.loc.2)
  %t30 = load ptr, ptr %t9
  call void @cool_gen_free_at(ptr %t30, ptr @.loc.3)
  %t31 = load i64, ptr %t20
  %t32 = icmp eq i64 %t31, 2
  br i1 %t32, label %L0, label %L1
L0:
  %t33 = load i64, ptr %t24
  %t34 = insertvalue { i64, ptr } undef, i64 %t33, 0
  %t35 = insertvalue { i64, ptr } %t34, ptr @.str.7, 1
  ret { i64, ptr } %t35
L1:
  %t36 = load i64, ptr %t24
  %t37 = load ptr, ptr %t28
  %t38 = insertvalue { i64, ptr } undef, i64 %t36, 0
  %t39 = insertvalue { i64, ptr } %t38, ptr %t37, 1
  ret { i64, ptr } %t39
}

define internal { i64, ptr } @try_poll$int64.d(%Future$int64 %a0) nobuiltin {
entry:
  %t0 = alloca %Future$int64
  %t4 = alloca ptr
  %t8 = alloca ptr
  %t18 = alloca i64
  %t22 = alloca i64
  %t26 = alloca ptr
  store %Future$int64 %a0, ptr %t0
  %t1 = getelementptr i64, ptr null, i64 1
  %t2 = ptrtoint ptr %t1 to i64
  %t3 = call ptr @cool_gen_alloc(i64 %t2)
  store ptr %t3, ptr %t4
  %t5 = getelementptr ptr, ptr null, i64 1
  %t6 = ptrtoint ptr %t5 to i64
  %t7 = call ptr @cool_gen_alloc(i64 %t6)
  store ptr %t7, ptr %t8
  %t9 = getelementptr %Future$int64, ptr %t0, i32 0, i32 0
  %t10 = load ptr, ptr %t9
  %t11 = getelementptr %Future$int64, ptr %t0, i32 0, i32 1
  %t12 = load i64, ptr %t11
  %t13 = load ptr, ptr %t4
  %t14 = load ptr, ptr %t8
  %t15 = getelementptr ptr, ptr null, i64 1
  %t16 = ptrtoint ptr %t15 to i64
  %t17 = call i64 @cool_future_try_w(ptr %t10, i64 %t12, ptr %t13, ptr %t14, i64 %t16)
  store i64 %t17, ptr %t18
  %t19 = load ptr, ptr %t4
  %t20 = getelementptr i64, ptr %t19, i64 0
  %t21 = load i64, ptr %t20
  store i64 %t21, ptr %t22
  %t23 = load ptr, ptr %t8
  %t24 = getelementptr ptr, ptr %t23, i64 0
  %t25 = load ptr, ptr %t24
  store ptr %t25, ptr %t26
  %t27 = load ptr, ptr %t4
  call void @cool_gen_free_at(ptr %t27, ptr @.loc.4)
  %t28 = load ptr, ptr %t8
  call void @cool_gen_free_at(ptr %t28, ptr @.loc.5)
  %t29 = load i64, ptr %t18
  %t30 = icmp eq i64 %t29, 2
  br i1 %t30, label %L0, label %L1
L0:
  %t31 = load i64, ptr %t22
  %t32 = insertvalue { i64, ptr } undef, i64 %t31, 0
  %t33 = insertvalue { i64, ptr } %t32, ptr @.str.8, 1
  ret { i64, ptr } %t33
L1:
  %t34 = load i64, ptr %t22
  %t35 = load ptr, ptr %t26
  %t36 = insertvalue { i64, ptr } undef, i64 %t34, 0
  %t37 = insertvalue { i64, ptr } %t36, ptr %t35, 1
  ret { i64, ptr } %t37
}

define internal ptr @complete$int64.d(%Future$int64 %a0, i64 %a1, ptr %a2) nobuiltin {
entry:
  %t0 = alloca %Future$int64
  %t1 = alloca i64
  %t2 = alloca ptr
  store %Future$int64 %a0, ptr %t0
  store i64 %a1, ptr %t1
  store ptr %a2, ptr %t2
  %t3 = getelementptr %Future$int64, ptr %t0, i32 0, i32 0
  %t4 = load ptr, ptr %t3
  %t5 = getelementptr %Future$int64, ptr %t0, i32 0, i32 1
  %t6 = load i64, ptr %t5
  %t7 = load i64, ptr %t1
  %t8 = load ptr, ptr %t2
  %t9 = call ptr @complete_raw$int64.d(ptr %t4, i64 %t6, i64 %t7, ptr %t8)
  ret ptr %t9
}

define internal ptr @complete_raw$int64.d(ptr %a0, i64 %a1, i64 %a2, ptr %a3) nobuiltin {
entry:
  %t0 = alloca ptr
  %t1 = alloca i64
  %t2 = alloca i64
  %t3 = alloca ptr
  %t7 = alloca ptr
  %t14 = alloca ptr
  %t26 = alloca i64
  store ptr %a0, ptr %t0
  store i64 %a1, ptr %t1
  store i64 %a2, ptr %t2
  store ptr %a3, ptr %t3
  %t4 = getelementptr i64, ptr null, i64 1
  %t5 = ptrtoint ptr %t4 to i64
  %t6 = call ptr @cool_gen_alloc(i64 %t5)
  store ptr %t6, ptr %t7
  %t8 = load ptr, ptr %t7
  %t9 = getelementptr i64, ptr %t8, i64 0
  %t10 = load i64, ptr %t2
  store i64 %t10, ptr %t9
  %t11 = getelementptr ptr, ptr null, i64 1
  %t12 = ptrtoint ptr %t11 to i64
  %t13 = call ptr @cool_gen_alloc(i64 %t12)
  store ptr %t13, ptr %t14
  %t15 = load ptr, ptr %t14
  %t16 = getelementptr ptr, ptr %t15, i64 0
  %t17 = load ptr, ptr %t3
  store ptr %t17, ptr %t16
  %t18 = load ptr, ptr %t3
  %t19 = load ptr, ptr %t0
  %t20 = load i64, ptr %t1
  %t21 = load ptr, ptr %t7
  %t22 = load ptr, ptr %t14
  %t23 = getelementptr ptr, ptr null, i64 1
  %t24 = ptrtoint ptr %t23 to i64
  %t25 = call i64 @cool_future_complete_w(ptr %t19, i64 %t20, ptr %t21, ptr %t22, i64 %t24)
  store i64 %t25, ptr %t26
  %t27 = load ptr, ptr %t7
  call void @cool_gen_free_at(ptr %t27, ptr @.loc.6)
  %t28 = load ptr, ptr %t14
  call void @cool_gen_free_at(ptr %t28, ptr @.loc.7)
  %t29 = load i64, ptr %t26
  %t30 = icmp eq i64 %t29, 1
  br i1 %t30, label %L0, label %L1
L0:
  ret ptr @.str.9
L1:
  ret ptr null
}

define internal %Future$int64 @future_new$int64.d() nobuiltin {
entry:
  %t3 = alloca ptr
  %t0 = getelementptr i64, ptr null, i64 1
  %t1 = ptrtoint ptr %t0 to i64
  %t2 = call ptr @cool_future_new(i64 %t1)
  store ptr %t2, ptr %t3
  %t4 = load ptr, ptr %t3
  %t5 = insertvalue %Future$int64 undef, ptr %t4, 0
  %t6 = load ptr, ptr %t3
  %t7 = call i64 @cool_future_gen(ptr %t6)
  %t8 = insertvalue %Future$int64 %t5, i64 %t7, 1
  ret %Future$int64 %t8
}

