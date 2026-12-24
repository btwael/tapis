//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

bool find(int array[], int v, int i, int N) {
  if(i < N) {
    if(array[i] == v) {
      return true;
    }
    return find(array, v, i + 1, N);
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
  bool found = find(array, v, 0, N);
  //*-- specification
  assert_exp("(=> found (exists ((k Int)) (and (<= 0 k) (< k N) (= ([] array k) v))))");

  return 0;
}
