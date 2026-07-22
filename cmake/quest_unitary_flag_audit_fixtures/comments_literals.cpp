// *matrix.isApproxUnitary = 0;
/* matrix.isApproxUnitary[0] = 0; */
char const* harmless_unitary_flag_text = "*matrix.isApproxUnitary = 1;";
char harmless_flag_character = 'i';
char const* harmless_raw_flag_text = R"cpp(matrix.isApproxUnitary += 1)cpp";
