#include <hdf5.h>
#include <hdf5_hl.h>

int main(void) {
  hid_t properties = H5Pcreate(H5P_FILE_ACCESS);
  if (properties < 0 || H5Pset_fapl_core(properties, 4096, 0) < 0) {
    return 1;
  }

  hid_t file = H5Fcreate("in-memory.h5", H5F_ACC_TRUNC, H5P_DEFAULT, properties);
  H5Pclose(properties);
  if (file < 0) {
    return 2;
  }

  const hsize_t dimensions[1] = {3};
  const int values[3] = {2, 3, 5};
  int loaded[3] = {0, 0, 0};
  const herr_t wrote = H5LTmake_dataset_int(file, "values", 1, dimensions, values);
  const herr_t read = H5LTread_dataset_int(file, "values", loaded);
  const herr_t closed = H5Fclose(file);
  return wrote >= 0 && read >= 0 && closed >= 0 &&
                 loaded[0] == 2 && loaded[1] == 3 && loaded[2] == 5
             ? 0
             : 3;
}
