auto helper_flag(CompMatr& matrix) -> int* {
	return matrix.isApproxUnitary;
}

void helper_return_write(CompMatr& matrix) {
	*helper_flag(matrix) = 0;
}
