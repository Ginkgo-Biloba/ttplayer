# TTPlayer-Rebuild C++ 代码风格规范

## 命名与工程约定

- **宏前缀**：项目自定义宏统一以 `TT_` 开头，全大写加下划线（例如 `TT_LOG_INFO`、`TT_CHECK_HR`、`TT_NONCOPYABLE`）。
- **命名空间**：根命名空间为 `tt`，按模块划分子命名空间：`tt::core`、`tt::skin`、`tt::win`、`tt::render`、`tt::audio`、`tt::lyrics`、`tt::visual`、`tt::convert`、`tt::viewer`。
- **匿名命名空间**：**禁止**使用匿名 `namespace`。文件内部辅助符号使用 `static` 或放入 `tt::detail`（或当前模块命名空间）。
- **头文件保护**：统一使用 `#pragma once`。
- **字符串与字符集**：内部统一使用 UTF-16（`wchar_t` / `std::wstring` / `std::wstring_view`）；**禁止**使用 `_T` 宏和 `_t*` 泛型函数；Win32 / CRT 接口显式调用 `W` / `w` 宽字符版本。
- **类型与类名**：类、结构体、`enum class` 使用 `PascalCase`（例如 `SkinModel`）。
- **成员变量**：使用小写加下划线 `snake_case`，**禁止**添加任何前后缀（如 `_x`、`x_`、`m_`、`b_`、`s_`）。
- **成员函数 / 普通函数**：使用小写开头驼峰 `camelCase`（例如 `setValue`、`hitTest`）。
- **参数冲突处理**：如果函数参数名与成员变量名相同，给参数添加 `_in` 后缀。
- **类型别名**：使用 `using`，不用 `typedef`。
- **指针判断**：禁止 `ptr == nullptr` 或 `ptr == NULL`。条件判断直接使用 `if (ptr)` / `if (!ptr)`；需要显式转成 `bool`（如函数参数、返回值）时使用 `static_cast<bool>(ptr)`。
- **无符号索引边界检查**：容器/数组下标及 `CB_GETCURSEL` / `LB_GETCURSEL` 等可能返回 `-1`（`CB_ERR` / `LB_ERR`）的索引返回值，优先转为 `size_t` 并仅做单次上界判断 `if (idx < arr.size())`（负值会自然回绕为极大无符号数被拒绝）；固定选项表优先使用单一 `constexpr std::array` 定义，禁止多处重复维护数组与计数。
- **Lambda**：尽量少用 lambda，仅允许极简的一两行回调（如 `std::sort` 比较器）；超过 6 条逻辑语句禁止使用 lambda，改用命名函数或仿函数 `struct`。
- **日志与输出**：禁止在日志中输出 Emoji 符号（处理 Emoji 逻辑本身除外）。不使用 `printf` / `fprintf`，统一使用项目日志宏（`TT_LOG_*`）或宽字符安全格式化封装。

## 缩进与格式化

- 缩进统一使用 **2 空格**，UTF-8 无 BOM，LF 换行。

## East Const

使用 East Const 风格：将 `const` 始终放在被修饰类型的右侧。

示例：
- `int const x`（不用 `const int x`）
- `wchar_t const* p`（不用 `const wchar_t* p`）
- `double const* const p`（不用 `const double* const p`）
- `SkinModel const& model`（不用 `const SkinModel& model`）

## 大括号

严格遵循以下优先级顺序处理大括号 `{}` 的去留：

### 优先级 1：绝对安全禁令

无论代码是否只有一行，命中以下任何一种情况时必须保留大括号 `{}`，禁止省略：

- **多语句同行**：一行包含超过一个分号 `;`（`for` 循环头除外），例如 `if (c) { a = b; b = c; }`。
- **变量声明**：Body 是变量声明（以类型名或 `auto` 开头），例如 `if (c) { int x = 1; }`。
- **宏调用风险**：Body 是全大写的函数调用（可能展开为多条语句），例如 `if (err) { TT_LOG_ERROR(L"failed"); }`。
- **悬挂 Else**：`if (A) { if (B) ... } else ...` 结构且内层 `if` 没有 `else`，必须保留外层括号。
- **`do...while` 结构**：始终保留 `do` 后的大括号。

### 优先级 2：真·单行简化规则

通过上述安全检查后，如果控制流 Body 满足以下所有条件，去掉大括号：

- 物理单行：Body 与控制语句在同一行，或紧接在下一行。
- 逻辑单语句：仅包含一个逻辑分号 `;`。
- 无复杂嵌套：不包含通过大括号强制分割的子块。

示例：

```cpp
if (x > 0)
  return x;

for (int i = 0; i < n; ++i)
  sum += i;
```

### 优先级 3：深层嵌套的奇偶规则

无法满足单行规则的多行代码块或嵌套结构，按嵌套深度处理：

- 奇数层（Level 1, 3...）：保留大括号。
- 偶数层（Level 2, 4...）：去掉大括号。

示例：

```cpp
// Level 1 (Odd): Keep Braces
for (int i = 0; i < n; ++i) {
  // Level 2 (Even): Remove Braces
  for (int j = 0; j < n; ++j)
    // Level 3 (Odd): Keep Braces
    for (int k = 0; k < n; ++k) {
      // Level 4 (Even): Remove Braces
      sum += ptr[i][j][k];
    }
}
```

## 指针和引用对齐

### 默认规则：紧贴类型

单行只声明一个变量时，将 `*` 或 `&` 紧贴在类型的右侧，与变量名之间留一个空格：

```cpp
int* p;
wchar_t& ref = c;
int const* ptr;
```

### 例外规则：紧贴变量名

单行声明多个变量（逗号分隔）时，将 `*` 或 `&` 紧贴在变量名的左侧：

```cpp
int *a, *b;
float *c, d;
wchar_t *p, v, *q;
```
