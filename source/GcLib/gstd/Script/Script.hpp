#pragma once

#include "../../pch.h"

#include "ValueVector.hpp"
#include "ScriptFunction.hpp"
#include "Parser.hpp"

namespace gstd {
	class script_type_manager {
		static script_type_manager* base_;
	public:
		script_type_manager();

		static type_data* get_null_type() { return base_->null_type; }
		static type_data* get_int_type() { return base_->int_type; }
		static type_data* get_float_type() { return base_->float_type; }
		static type_data* get_char_type() { return base_->char_type; }
		static type_data* get_boolean_type() { return base_->boolean_type; }
		static type_data* get_ptr_type() { return base_->ptr_type; }
		
		static type_data* get_null_array_type() { return base_->null_array_type; }
		static type_data* get_string_type() { return base_->string_type; }
		static type_data* get_int_array_type() { return base_->int_array_type; }
		static type_data* get_float_array_type() { return base_->float_array_type; }

		type_data* get_type(type_data* type);
		type_data* get_type(type_data::type_kind kind);
		type_data* get_array_type(type_data* element);

		static script_type_manager* get_instance() { return base_; }
	private:
		script_type_manager(const script_type_manager& src);

		std::set<type_data> types;

		//Common types for quick access without std::set traversal
		type_data* null_type;
		type_data* int_type;
		type_data* float_type;
		type_data* char_type;
		type_data* boolean_type;
		type_data* ptr_type;

		type_data* null_array_type;
		type_data* string_type;
		type_data* int_array_type;
		type_data* float_array_type;

		inline static type_data* deref_itr(std::set<type_data>::iterator& itr) {
			return const_cast<type_data*>(&*itr);
		}
	};

	class script_engine {
	public:
		script_engine(const std::wstring& source, std::vector<function>* list_func, std::vector<constant>* list_const);
		script_engine(const std::vector<char>& source, std::vector<function>* list_func, std::vector<constant>* list_const);
		script_engine(const wchar_t* source, const wchar_t* end, std::vector<function>* list_func, std::vector<constant>* list_const);
		virtual ~script_engine();

		void init(const wchar_t* source, const wchar_t* end, std::vector<function>* list_func, std::vector<constant>* list_const);

		script_engine& operator=(const script_engine& source) = default;

		bool get_error() { return error; }
		std::wstring& get_error_message() { return error_message; }
		int get_error_line() { return error_line; }

		script_block* new_block(int level, block_kind kind);
	public:
		void* data;		// Client script pointer

		bool error;
		std::wstring error_message;
		int error_line;

		std::list<script_block> blocks;
		script_block* main_block;
		std::map<std::string, script_block*> events;
	};

	class script_machine;
	template<typename T, size_t Chunk = 1024>
	class EnvironmentAllocator : NonCopyable, NonMovable {
	public:
		using pointer = T*;
	private:
		// hack to allocate uninitialized memory for T
		// (`environment` doesn't have a default ctor)
		struct alignas(alignof(T)) UninitT {
			std::byte data[sizeof(T)];
		};
		
		std::vector<unique_ptr<UninitT[]>> chunks_;
		std::vector<pointer> freeEnvironments_;
		
		uint64_t totalAllocated_{};
		uint64_t totalObtained{};
		uint64_t totalReturned{};

		void AllocateChunk() {
			auto chunk = std::make_unique_for_overwrite<UninitT[]>(Chunk);

			// add in reverse order for pop_back to work sequentially
			for (size_t i = Chunk; i > 0; --i) {
				freeEnvironments_.push_back(reinterpret_cast<pointer>(&chunk[i - 1]));
			}

			chunks_.push_back(std::move(chunk));
			
			totalAllocated_ += Chunk;
		}
	public:
		~EnvironmentAllocator() {
			assert(freeEnvironments_.size() == totalAllocated_ 
				&& "EnvironmentAllocator destroyed with outstanding allocations!");

			chunks_.clear();
		}

		_NODISCARD pointer Allocate() {
			if (freeEnvironments_.empty()) {
				AllocateChunk();
			}

			auto ptr = freeEnvironments_.back();
			freeEnvironments_.pop_back();
			
			++totalObtained;

			return ptr;
		}
		void Deallocate(pointer p) noexcept {
			if (p != nullptr) {
				freeEnvironments_.push_back(p);
				
				++totalReturned;
			}
		}
	};
	
	class script_machine {
	public:
		class environment;
		using env_ptr = shared_ptr<environment>;

		class environment {
			friend script_machine;
		public:
			script_machine* machine;
			env_ptr parent;

			script_block* sub;
			int ip;

			std::vector<value> variables;
			std::vector<value> stack;

			bool hasResult;
			int waitCount;
		public:
			environment(script_machine* machine);
			environment(script_machine* machine, env_ptr parent, script_block* sub);

			//environment& operator=(const environment& other) = delete;
		};
	public:
		enum class MachineState {
			Running,
			Stopped,
			Finished,
			Error,
			Terminated,
		};
	public:
		void* data;		// Pointer to client script class

		script_engine* engine;

		bool error;
		std::wstring error_message;
		int error_line;

		MachineState state;

		//! IMPORTANT: don't move this declaration (destructor must be called last)
		EnvironmentAllocator<environment> allocator_;

		std::list<env_ptr> list_parent_environment;

		std::list<env_ptr> threads;
		std::list<env_ptr>::iterator current_thread_index;
	private:
		_NODISCARD env_ptr get_new_environment(const env_ptr& parent, script_block* sub);
	public:
		script_machine(script_engine* the_engine);
		virtual ~script_machine();

		void interrupt(script_block* sub);
		env_ptr add_thread(script_block* sub);
		env_ptr add_child_block(script_block* sub);
	public:
		void reset();
		void run();

		void call(const std::string& event_name);
		void call(std::map<std::string, script_block*>::iterator event_itr);

		MachineState get_state() const { return state; }

		bool get_error() const { return error; }
		const std::wstring& get_error_message() const { return error_message; }
		int get_error_line() const { return error_line; }

		void raise_error(const std::wstring& message) {
			error = true;
			error_message = message;
			
			state = MachineState::Error;
		}
		void raise_error(const std::string& message) {
			error = true;
			error_message = StringUtility::ConvertMultiToWide(message);
			
			state = MachineState::Error;
		}
		void terminate(const std::wstring& message) {
			raise_error(message);
			
			state = MachineState::Terminated;
		}

		script_engine* get_engine() { return engine; }

		bool has_event(const std::string& event_name, std::map<std::string, script_block*>::iterator& res);
		int get_current_line();
		int get_current_thread_addr() { return (int)current_thread_index._Ptr; }

		size_t get_thread_count() const { return threads.size(); }
	private:
		void yield() {
			if (current_thread_index == threads.begin())
				current_thread_index = std::prev(threads.end());
			else
				--current_thread_index;
		}

		void run_code();

		template<bool ALLOW_NULL>
		value* find_variable_symbol(env_ptr current_env, code* c,
			uint32_t level, uint32_t variable);
	};
}
