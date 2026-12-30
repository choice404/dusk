/* examples/csource_runtime_private_names_ok.dusk's C source: two functions spelled
   like helpers the runtime's C files keep to themselves. */

int cool_proc_pipe(int ends[2]) {
    ends[0] = 8;
    ends[1] = 9;
    return ends[0] + ends[1];
}

int cool_proc_lift(int fd) {
    return fd + 25;
}

long private_names_sum(void) {
    int ends[2];
    return cool_proc_pipe(ends) + cool_proc_lift(0);
}
