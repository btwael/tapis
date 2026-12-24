//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

bool rec_array_find(int array[], int v, int j) {
  if(j > 0) {
    if(array[j - 1] == v) {
      return true;
    }
    return rec_array_find(array, v, j - 1);
  }
  return false;
}

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  int v;
  //*-- computation
  bool found = rec_array_find(array, v, N);
  //*-- specification
  assert_exp("(=> found (exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) v))))");

  return 0;

}
