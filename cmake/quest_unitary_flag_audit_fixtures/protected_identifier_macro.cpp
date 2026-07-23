// clang-format off
#define flag_state flag_state = 0; int& mutable_flag
auto const flag_state = *matrix.matrix_->isApproxUnitary;
#undef flag_state
mutable_flag = 0;
// clang-format on
