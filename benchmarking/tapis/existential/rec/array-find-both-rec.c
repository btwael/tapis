//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

bool rec_array_find(int array[], int v, unsigned int i, int j, unsigned int N) {
  if(i < N && j > 0 && i <= j) {
    if(array[i] == v) {
      return true;
    }
    if(array[j - 1] == v) {
      return true;
    }
    return rec_array_find(array, v, i + 1, j - 1, N);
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
  bool found = rec_array_find(array, v, 0, N, N);
  //*-- specification
  assert_exp("(=> found (exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) v))))");

  return 0;

}
