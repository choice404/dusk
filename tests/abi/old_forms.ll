; ModuleID = 'dusk'
target triple = "x86_64-pc-linux-gnu"

@.str.0 = private unnamed_addr constant [4 x i8] c"old\00"
@.str.1 = private unnamed_addr constant [7 x i8] c" forms\00"
@.str.2 = private unnamed_addr constant [10 x i8] c"old forms\00"
@.str.3 = private unnamed_addr constant [5 x i8] c"true\00"
@.str.4 = private unnamed_addr constant [6 x i8] c"false\00"
@.str.5 = private unnamed_addr constant [28 x i8] c"tests/abi/old_forms.dusk:17\00"
@.str.6 = private unnamed_addr constant [2 x i8] c"\0A\00"
@.str.7 = private unnamed_addr constant [28 x i8] c"tests/abi/old_forms.dusk:23\00"
@.str.8 = private unnamed_addr constant [2 x i8] c"-\00"
@.str.9 = private unnamed_addr constant [6 x i8] c" and \00"
@.str.10 = private unnamed_addr constant [33 x i8] c"target/testrun/abi_old_forms.txt\00"
@.str.11 = private unnamed_addr constant [18 x i8] c"cannot write file\00"
@.str.12 = private unnamed_addr constant [17 x i8] c"cannot read file\00"
@.str.13 = private unnamed_addr constant [1 x i8] c"\00"
@.str.14 = private unnamed_addr constant [4 x i8] c"2.5\00"
@.str.15 = private unnamed_addr constant [19 x i8] c"cannot parse float\00"
@.str.16 = private unnamed_addr constant [13 x i8] c"end of input\00"
@.str.17 = private unnamed_addr constant [4 x i8] c"an \00"
@.str.18 = private unnamed_addr constant [7 x i8] c" error\00"
@.loc.0 = private unnamed_addr constant [28 x i8] c"tests/abi/old_forms.dusk:44\00"
@.loc.1 = private unnamed_addr constant [28 x i8] c"tests/abi/old_forms.dusk:45\00"
@.loc.2 = private unnamed_addr constant [28 x i8] c"tests/abi/old_forms.dusk:46\00"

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
declare i64 @cool_hash_str(ptr)
declare void @cool_str_index_at(ptr, i64, ptr)
declare i64 @cool_text_len(ptr)
declare ptr @cool_fsb_new()
declare void @cool_fsb_cstr(ptr, ptr)
declare void @cool_fsb_bytes(ptr, ptr, i64)
declare void @cool_fsb_i64(ptr, i64)
declare void @cool_fsb_f64(ptr, double)
declare ptr @cool_fsb_fin(ptr)
declare void @cool_gen_free_at(ptr, ptr)

define i32 @main() nobuiltin {
entry:
  %t0 = alloca i8
  %t1 = alloca ptr
  %t4 = alloca ptr
  %t19 = alloca i8
  %t20 = alloca i64
  %t23 = alloca ptr
  %t24 = alloca i64
  %t25 = alloca i8
  %t26 = alloca i64
  %t47 = alloca { ptr, i64 }
  %t55 = alloca ptr
  %t59 = alloca ptr
  %t65 = alloca ptr
  %t77 = alloca ptr
  %t79 = alloca ptr
  %t84 = alloca i64
  %t92 = alloca double
  %t94 = alloca ptr
  %t106 = alloca ptr
  %t108 = alloca ptr
  %t122 = alloca ptr
  call void @cool_gc_anchor(ptr %t0)
  store ptr @.str.0, ptr %t1
  %t2 = load ptr, ptr %t1
  %t3 = call ptr @cool_str_concat(ptr %t2, ptr @.str.1)
  store ptr %t3, ptr %t4
  %t5 = load ptr, ptr %t4
  call void @cool_println_cstr(ptr %t5)
  %t6 = load ptr, ptr %t4
  %t7 = call i64 @cool_str_eq(ptr %t6, ptr @.str.2)
  %t8 = icmp ne i64 %t7, 0
  %t9 = select i1 %t8, ptr @.str.3, ptr @.str.4
  call void @cool_println_cstr(ptr %t9)
  %t10 = load ptr, ptr %t4
  %t11 = call i64 @cool_str_eq(ptr %t10, ptr @.str.2)
  %t12 = icmp eq i64 %t11, 0
  %t13 = select i1 %t12, ptr @.str.3, ptr @.str.4
  call void @cool_println_cstr(ptr %t13)
  %t14 = load ptr, ptr %t4
  %t15 = call i64 @cool_hash_str(ptr %t14)
  call void @cool_println_i64(i64 %t15)
  %t16 = load ptr, ptr %t4
  call void @cool_str_index_at(ptr %t16, i64 4, ptr @.str.5)
  %t17 = getelementptr i8, ptr %t16, i64 4
  %t18 = load i8, ptr %t17
  store i8 %t18, ptr %t19
  call void @cool_print_bytes(ptr %t19, i64 1)
  call void @cool_print_cstr(ptr @.str.6)
  store i64 0, ptr %t20
  %t21 = load ptr, ptr %t4
  %t22 = call i64 @cool_text_len(ptr %t21)
  store ptr %t21, ptr %t23
  store i64 %t22, ptr %t24
  store i64 0, ptr %t26
  br label %L0
L0:
  %t27 = load i64, ptr %t26
  %t28 = load i64, ptr %t24
  %t29 = icmp slt i64 %t27, %t28
  br i1 %t29, label %L1, label %L3
L1:
  %t30 = load i64, ptr %t26
  %t31 = load ptr, ptr %t23
  %t32 = getelementptr i8, ptr %t31, i64 %t30
  %t33 = load i8, ptr %t32
  store i8 %t33, ptr %t25
  %t34 = load i64, ptr %t20
  %t35 = add i64 %t34, 1
  store i64 %t35, ptr %t20
  br label %L2
L2:
  %t36 = load i64, ptr %t26
  %t37 = add i64 %t36, 1
  store i64 %t37, ptr %t26
  br label %L0
L3:
  %t38 = load i64, ptr %t20
  call void @cool_println_i64(i64 %t38)
  %t39 = load ptr, ptr %t4
  %t40 = call i64 @cool_text_len(ptr %t39)
  %t41 = icmp ugt i64 0, 3
  br i1 %t41, label %L4, label %L5
L4:
  call void @cool_bounds_fault_at(ptr @.str.7)
  br label %L5
L5:
  %t42 = icmp ugt i64 3, %t40
  br i1 %t42, label %L6, label %L7
L6:
  call void @cool_bounds_fault_at(ptr @.str.7)
  br label %L7
L7:
  %t43 = sub i64 3, 0
  %t44 = getelementptr i8, ptr %t39, i64 0
  %t45 = insertvalue { ptr, i64 } undef, ptr %t44, 0
  %t46 = insertvalue { ptr, i64 } %t45, i64 %t43, 1
  store { ptr, i64 } %t46, ptr %t47
  %t48 = load { ptr, i64 }, ptr %t47
  %t49 = extractvalue { ptr, i64 } %t48, 0
  %t50 = extractvalue { ptr, i64 } %t48, 1
  call void @cool_print_bytes(ptr %t49, i64 %t50)
  call void @cool_print_cstr(ptr @.str.6)
  %t51 = call ptr @cool_fsb_new()
  %t52 = load ptr, ptr %t1
  call void @cool_fsb_cstr(ptr %t51, ptr %t52)
  call void @cool_fsb_cstr(ptr %t51, ptr @.str.8)
  %t53 = load i64, ptr %t20
  call void @cool_fsb_i64(ptr %t51, i64 %t53)
  %t54 = call ptr @cool_fsb_fin(ptr %t51)
  store ptr %t54, ptr %t55
  %t56 = load ptr, ptr %t55
  call void @cool_println_cstr(ptr %t56)
  %t57 = load ptr, ptr %t1
  call void @cool_print_cstr(ptr %t57)
  call void @cool_print_cstr(ptr @.str.9)
  %t58 = load i64, ptr %t20
  call void @cool_print_i64(i64 %t58)
  call void @cool_print_cstr(ptr @.str.6)
  store ptr @.str.10, ptr %t59
  %t60 = load ptr, ptr %t59
  %t61 = load ptr, ptr %t4
  %t62 = call i64 @cool_write_file(ptr %t60, ptr %t61)
  %t63 = icmp slt i64 %t62, 0
  %t64 = select i1 %t63, ptr @.str.11, ptr null
  store ptr %t64, ptr %t65
  %t66 = load ptr, ptr %t65
  %t67 = icmp ne ptr %t66, null
  %t68 = select i1 %t67, ptr @.str.3, ptr @.str.4
  call void @cool_println_cstr(ptr %t68)
  %t69 = load ptr, ptr %t59
  %t70 = call ptr @cool_read_file(ptr %t69)
  %t71 = icmp eq ptr %t70, null
  %t72 = select i1 %t71, ptr @.str.12, ptr null
  %t73 = select i1 %t71, ptr @.str.13, ptr %t70
  %t74 = insertvalue { ptr, ptr } undef, ptr %t73, 0
  %t75 = insertvalue { ptr, ptr } %t74, ptr %t72, 1
  %t76 = extractvalue { ptr, ptr } %t75, 0
  store ptr %t76, ptr %t77
  %t78 = extractvalue { ptr, ptr } %t75, 1
  store ptr %t78, ptr %t79
  %t80 = load ptr, ptr %t79
  %t81 = icmp ne ptr %t80, null
  %t82 = select i1 %t81, ptr @.str.3, ptr @.str.4
  call void @cool_println_cstr(ptr %t82)
  %t83 = load ptr, ptr %t77
  call void @cool_println_cstr(ptr %t83)
  %t85 = call double @cool_parse_float(ptr @.str.14, ptr %t84)
  %t86 = load i64, ptr %t84
  %t87 = icmp eq i64 %t86, 0
  %t88 = select i1 %t87, ptr @.str.15, ptr null
  %t89 = insertvalue { double, ptr } undef, double %t85, 0
  %t90 = insertvalue { double, ptr } %t89, ptr %t88, 1
  %t91 = extractvalue { double, ptr } %t90, 0
  store double %t91, ptr %t92
  %t93 = extractvalue { double, ptr } %t90, 1
  store ptr %t93, ptr %t94
  %t95 = load double, ptr %t92
  call void @cool_println_f64(double %t95)
  %t96 = load ptr, ptr %t94
  %t97 = icmp ne ptr %t96, null
  %t98 = select i1 %t97, ptr @.str.3, ptr @.str.4
  call void @cool_println_cstr(ptr %t98)
  %t99 = call ptr @cool_read_line()
  %t100 = icmp eq ptr %t99, null
  %t101 = select i1 %t100, ptr @.str.16, ptr null
  %t102 = select i1 %t100, ptr @.str.13, ptr %t99
  %t103 = insertvalue { ptr, ptr } undef, ptr %t102, 0
  %t104 = insertvalue { ptr, ptr } %t103, ptr %t101, 1
  %t105 = extractvalue { ptr, ptr } %t104, 0
  store ptr %t105, ptr %t106
  %t107 = extractvalue { ptr, ptr } %t104, 1
  store ptr %t107, ptr %t108
  %t109 = load ptr, ptr %t108
  %t110 = icmp ne ptr %t109, null
  %t111 = select i1 %t110, ptr @.str.3, ptr @.str.4
  call void @cool_println_cstr(ptr %t111)
  %t112 = load ptr, ptr %t108
  %t113 = icmp eq ptr %t112, null
  %t114 = select i1 %t113, ptr @.str.13, ptr %t112
  call void @cool_println_cstr(ptr %t114)
  %t115 = load ptr, ptr %t106
  %t116 = call i64 @cool_str_eq(ptr %t115, ptr @.str.13)
  %t117 = icmp ne i64 %t116, 0
  %t118 = select i1 %t117, ptr @.str.3, ptr @.str.4
  call void @cool_println_cstr(ptr %t118)
  %t119 = load ptr, ptr %t1
  %t120 = call ptr @cool_str_concat(ptr @.str.17, ptr %t119)
  %t121 = call ptr @cool_str_concat(ptr %t120, ptr @.str.18)
  store ptr %t121, ptr %t122
  %t123 = load ptr, ptr %t122
  %t124 = icmp eq ptr %t123, null
  %t125 = select i1 %t124, ptr @.str.13, ptr %t123
  call void @cool_println_cstr(ptr %t125)
  %t126 = load ptr, ptr %t122
  %t127 = load ptr, ptr %t77
  call void @cool_gen_free_at(ptr %t127, ptr @.loc.0)
  %t128 = load ptr, ptr %t55
  call void @cool_gen_free_at(ptr %t128, ptr @.loc.1)
  %t129 = load ptr, ptr %t4
  call void @cool_gen_free_at(ptr %t129, ptr @.loc.2)
  %t130 = trunc i64 0 to i32
  ret i32 %t130
}

