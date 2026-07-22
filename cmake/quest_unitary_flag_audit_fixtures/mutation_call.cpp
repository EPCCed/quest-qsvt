void mutate_flag(int* flag);

void mutation_call(CompMatr& matrix) {
	mutate_flag(matrix.isApproxUnitary);
}
