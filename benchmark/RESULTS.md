# Sonuçlar

Bu dosyayı `run.py` üretir, elle değiştirmeyin. Ölçülerin tanımı [README.md](README.md) içindedir.

## Hız, C++'a göre yüzde

C++ = %100. Büyük değer daha hızlıdır: %50 yarı hız, %200 iki kat hız demektir.

| Dil | fib | collatz | nqueens | mandelbrot | nbody | matmul | sieve | mergesort | hashmap | binarytrees |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| C++ | %100 | %100 | %100 | %100 | %100 | %100 | %100 | %100 | %100 | %100 |
| Rust | %106 | %105 | %100 | %100 | %136 | %109 | %84 | %92 | %101 | %83 |
| Go | %72 | %50 | %99 | %92 | %70 | %23 | %83 | %85 | %83 | %173 |
| Java | %87 | %46 | %98 | %97 | %67 | %89 | %62 | %87 | %84 | %622 |
| saQut v2 | %104 | %102 | %78 | %94 | %52 | %98 | %71 | %74 | %89 | %155 |
| saQut v1 (JIT) | %11 | %8,5 | %35 | %91 | %4,6 | %1,4 | %6,9 | %14 | %9,7 | %14 |
| saQut v1 (VM) | %1,5 | %0,9 | %3,9 | %2,2 | %1,1 | %0,2 | %1,5 | %2,2 | %3,8 | %8,8 |

![Genel sıralama](results/overall.svg)

![Algoritma başına C++'a oran](results/ratio.svg)

## v2, v1'den kaç kat hızlı

| Algoritma | v1 JIT'e göre | v1 VM'e göre |
|---|---:|---:|
| `fib` | 9.38x | 68.1x |
| `collatz` | 12.0x | 108x |
| `nqueens` | 2.21x | 20.3x |
| `mandelbrot` | 1.04x | 43.6x |
| `nbody` | 11.3x | 47.8x |
| `matmul` | 67.8x | 544x |
| `sieve` | 10.2x | 47.5x |
| `mergesort` | 5.23x | 34.2x |
| `hashmap` | 9.21x | 23.2x |
| `binarytrees` | 10.8x | 17.8x |
| **geometrik ortalama** | **7.99x** | **50.8x** |

![v1 ve v2](results/v1-v2.svg)

## Kararlı süre (tur başına ms)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 30.5 | 28.8 | 42.6 | 35.1 | 29.4 | 276 | 2003 |
| `collatz` | 37.0 | 35.3 | 74.8 | 80.8 | 36.3 | 437 | 3937 |
| `nqueens` | 31.2 | 31.2 | 31.6 | 31.7 | 39.9 | 88.0 | 808 |
| `mandelbrot` | 58.9 | 58.8 | 64.2 | 60.8 | 62.5 | 65.0 | 2723 |
| `nbody` | 27.8 | 20.4 | 39.9 | 41.4 | 53.3 | 603 | 2549 |
| `matmul` | 11.4 | 10.4 | 49.9 | 12.7 | 11.6 | 786 | 6301 |
| `sieve` | 28.1 | 33.6 | 33.8 | 45.6 | 39.7 | 406 | 1886 |
| `mergesort` | 86.6 | 94.4 | 102 | 99.8 | 117 | 614 | 4014 |
| `hashmap` | 65.0 | 64.4 | 77.8 | 77.1 | 73.0 | 673 | 1698 |
| `binarytrees` | 85.6 | 103 | 49.4 | 13.8 | 55.1 | 597 | 978 |

## İlk tur (ms)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 32.3 | 53.0 | 45.8 | 39.3 | 29.6 | 283 | 1951 |
| `collatz` | 36.6 | 32.5 | 66.9 | 73.6 | 31.6 | 400 | 3228 |
| `nqueens` | 66.2 | 34.0 | 35.4 | 37.4 | 39.4 | 89.0 | 811 |
| `mandelbrot` | 60.2 | 61.6 | 68.1 | 67.1 | 62.3 | 95.0 | 2763 |
| `nbody` | 29.2 | 24.1 | 42.2 | 49.4 | 53.1 | 589 | 2561 |
| `matmul` | 11.9 | 15.7 | 53.8 | 41.6 | 12.2 | 792 | 6303 |
| `sieve` | 29.8 | 36.2 | 38.7 | 52.3 | 40.6 | 395 | 1886 |
| `mergesort` | 87.0 | 94.1 | 102 | 124 | 119 | 604 | 3985 |
| `hashmap` | 64.1 | 62.5 | 79.4 | 93.6 | 75.3 | 681 | 1639 |
| `binarytrees` | 87.8 | 108 | 68.1 | 26.2 | 57.7 | 650 | 1014 |

## Başlangıç (ms)

Derleme ya da JVM açılışı ile süre dışında tutulan veri hazırlığı.

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 4.85 | 3.15 | 4.94 | 48.3 | 108 | 4.84 | 0.90 |
| `collatz` | 4.78 | 3.14 | 5.43 | 31.4 | 85.3 | 12.5 | 5.60 |
| `nqueens` | 5.94 | 3.39 | 4.94 | 30.8 | 77.1 | 5.10 | 2.78 |
| `mandelbrot` | 4.39 | 3.15 | 4.56 | 31.0 | 85.2 | 12.2 | 5.72 |
| `nbody` | 2.82 | 3.41 | 4.21 | 32.0 | 109 | 15.1 | 7.10 |
| `matmul` | 5.66 | 6.62 | 7.14 | 35.8 | 122 | 20.4 | 67.8 |
| `sieve` | 5.30 | 2.74 | 3.53 | 32.4 | 92.9 | 16.7 | 15.7 |
| `mergesort` | 35.1 | 34.5 | 36.0 | 63.9 | 137 | 245 | 686 |
| `hashmap` | 78.3 | 61.6 | 65.5 | 118 | 163 | 527 | 1552 |
| `binarytrees` | 4.99 | 2.79 | 4.38 | 34.9 | 112 | 30.4 | 18.4 |

## Toplam süre, 7 tur (ms)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 220 | 228 | 305 | 302 | 315 | 2002 | 13952 |
| `collatz` | 257 | 246 | 518 | 581 | 331 | 2987 | 26677 |
| `nqueens` | 261 | 224 | 229 | 258 | 356 | 625 | 5665 |
| `mandelbrot` | 417 | 419 | 458 | 463 | 523 | 498 | 19115 |
| `nbody` | 200 | 152 | 286 | 336 | 486 | 4219 | 17948 |
| `matmul` | 87.4 | 90.7 | 359 | 208 | 205 | 5529 | 44082 |
| `sieve` | 203 | 240 | 248 | 358 | 374 | 2877 | 13189 |
| `mergesort` | 644 | 696 | 746 | 783 | 963 | 4507 | 28707 |
| `hashmap` | 536 | 511 | 620 | 675 | 674 | 5250 | 13279 |
| `binarytrees` | 608 | 732 | 370 | 155 | 500 | 4304 | 6922 |

## CPU süresi, bütün çekirdekler (ms)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 218 | 225 | 304 | 307 | 312 | 1985 | 13900 |
| `collatz` | 255 | 244 | 517 | 593 | 328 | 2969 | 26523 |
| `nqueens` | 257 | 222 | 227 | 266 | 353 | 620 | 5651 |
| `mandelbrot` | 415 | 416 | 457 | 478 | 521 | 493 | 18980 |
| `nbody` | 198 | 146 | 286 | 383 | 484 | 4198 | 17880 |
| `matmul` | 85.1 | 89.9 | 360 | 256 | 203 | 5501 | 43925 |
| `sieve` | 199 | 238 | 252 | 398 | 370 | 2861 | 13144 |
| `mergesort` | 640 | 692 | 749 | 842 | 958 | 4492 | 28606 |
| `hashmap` | 532 | 507 | 626 | 726 | 669 | 5219 | 13228 |
| `binarytrees` | 605 | 729 | 787 | 188 | 496 | 4270 | 6887 |

## En yüksek bellek (MB)

| Algoritma | C++ | Rust | Go | Java | saQut v2 | saQut v1 (JIT) | saQut v1 (VM) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `fib` | 4.13 | 2.36 | 5.59 | 45.6 | 74.7 | 6.01 | 4.61 |
| `collatz` | 4.13 | 2.36 | 5.60 | 46.0 | 74.9 | 6.01 | 4.64 |
| `nqueens` | 4.13 | 2.36 | 3.59 | 46.0 | 75.1 | 6.02 | 4.64 |
| `mandelbrot` | 4.13 | 2.36 | 5.60 | 46.2 | 76.9 | 6.04 | 4.72 |
| `nbody` | 4.13 | 2.36 | 5.60 | 46.7 | 76.7 | 7.95 | 4.98 |
| `matmul` | 7.75 | 6.03 | 16.0 | 68.6 | 81.5 | 18.7 | 17.2 |
| `sieve` | 13.7 | 11.9 | 26.3 | 119 | 84.8 | 301 | 305 |
| `mergesort` | 11.8 | 9.99 | 20.0 | 106 | 84.8 | 61.9 | 61.0 |
| `hashmap` | 43.8 | 42.0 | 52.7 | 332 | 116 | 296 | 298 |
| `binarytrees` | 8.13 | 6.36 | 10.4 | 153 | 79.6 | 53.6 | 52.4 |

![Bellek](results/memory.svg)

## Ölçümün güvenilirliği

Program başına süreç sayısı: 3 (v1 VM: 1). Ölçüm sırasında başka programların kullanmasına izin verilen CPU: en çok 0.5 çekirdek.

- Bu sınırı aşan ölçümler: `fib`/saQut v1 (VM)
- Süreçler arasında %10'dan fazla oynayanlar: yok

## Ortam

- **date:** 2026-12-26 19:10
- **cpu:** Intel(R) Core(TM) i5-10200H CPU @ 2.40GHz
- **threads:** 8
- **kernel:** 7.3.9-1-MANJARO
- **memory_gb:** 15
- **C++:** clang version 23.1.7
- **Rust:** rustc 1.98.1 (48a229cea 2026-09-01)
- **Go:** go version go1.27.5-X:nodwarf5 linux/amd64
- **Java:** openjdk version "27.0.1.1" 2026-11-17
- **saQut v1:** saQut 1.0.0, measured 2026-12-23
- **saQut v2:** saqut 2.0.0-rc.1 (SHA-256 65ea02df4a2bc7e2)
