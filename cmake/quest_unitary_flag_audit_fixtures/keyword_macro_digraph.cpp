%:define const &
auto const flag_state = *matrix.matrix_->isApproxUnitary;
%:undef const
flag_state = 0;
