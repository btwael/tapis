//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array1[N];
  int array2[N];
  int v;
  //*-- computation
  bool equals = true;
  unsigned int i = 0;
  unsigned int j = N;
  while(i < N && j > 0 && i <= j) {
    if(array1[i] != array2[i]) {
      equals = false;
    }
    if(array1[j - 1] != array2[j - 1]) {
      equals = false;
    }
    i++;
    j--;
  }
  //*-- specification
  assert_exp("(=> (not equals) (exists ((k Int)) (and (<= 0 k) (< k N) (not (= ([] array1 k) ([] array2 k))))))");

  return 0;
}
