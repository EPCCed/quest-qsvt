void reference_write(CompMatr& matrix) {
	int& flag = *matrix.isApproxUnitary;
	flag = 0;
}
