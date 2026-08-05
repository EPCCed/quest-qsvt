auto split_flag(CompMatr& matrix) -> int* {
	return matrix.isApproxUnitary;
}

void split_write(CompMatr& matrix) {
	auto* flag = split_flag(matrix);
	*flag = 0;
}
