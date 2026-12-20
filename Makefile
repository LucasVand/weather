CLANG_FORMAT ?= xcrun clang-format

.PHONY: format
format:
	find src shaders tests -type f \( -name '*.cpp' -o -name '*.hpp' -o -name '*.h' \
		-o -name '*.mm' -o -name '*.metal' \) -exec $(CLANG_FORMAT) -style=file -i {} +
