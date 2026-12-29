
#include <array>
#include <boost/callable_traits/args.hpp>
#include <boost/callable_traits/return_type.hpp>
#include <boost/type_traits/function_traits.hpp>
#include <cstddef>
#include <memory>
#include <nix/expr/eval-error.hh>
#include <nix/expr/eval.hh>
#include <nix/expr/nixexpr.hh>
#include <nix/expr/symbol-table.hh>
#include <nix/expr/value.hh>

#include <nix/util/logging.hh>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>
#include <type_traits>
#include <functional>
#include <gc/gc_allocator.h>
#include <nix/util/pos-idx.hh>
#include <boost/callable_traits.hpp>

#include "primitives.h"
#include "valueutil.h"
#include "exprutil.h"

namespace gpin{

using std::span;
using std::array;

using nix::Value;
using nix::ValueVector;
using nix::EvalState;
using nix::Env;

using nix::SymbolTable;
using nix::ExprSelect;
using nix::ExprCall;
using nix::ExprLet;
using nix::ExprWith;

struct ExprThunkify : public Expr{
	Expr* internal;
	ExprThunkify(Expr* ptr): internal(ptr){}
	virtual void show(const SymbolTable & symbols, std::ostream & str) const override{
		internal->show(symbols, str);
	}
	virtual void eval(EvalState &state, Env &env, Value &v) override{
		// This is illegal. Many callers of eval expect the value to not be a thunk.
		v.mkThunk(&env, internal);
	}
	virtual Value* maybeThunk(EvalState& state, Env& env) override{
		return internal->maybeThunk(state, env);
	};
	virtual nix::PosIdx getPos() const override{
		return internal->getPos();
	}
};

struct ExprValue : public Expr{
	Expr* internal;
	Value* value;
	ExprValue(){}
	ExprValue(Expr* internal0, Value* value0): internal(internal0), value(value0){}
	virtual void show(const SymbolTable & symbols, std::ostream & str) const override{
		internal->show(symbols, str);
	}
	virtual void eval(EvalState &state, Env &env, Value &v) override{
		state.forceValue(*value, internal->getPos());
		v = *value;
	}
	virtual Value* maybeThunk(EvalState& state, Env& env) override{
		return value;
	}
	virtual nix::PosIdx getPos() const override{
		return internal->getPos();
	}
};

template<typename T>
struct ExpressionReference : HashableExternalValue{
	Env* env;
	const T* internal;
};

namespace mod{

	bool symbol_empty(const nix::AttrName& name){
		return !name.symbol;
	}

	template<typename... Modifiers>
	struct Tuple : private std::tuple<Modifiers...>{
		static constexpr size_t extent = (Modifiers::extent + ...);
		using TargetType = std::common_type<typename Modifiers::TargetType...>;
	private:
		static consteval size_t cumulative(size_t index){
			constexpr std::array<size_t,extent> subExtents = {Modifiers::extent...};
			size_t sum = 0;
			for(size_t i = 0;i < index;i++){
				sum += subExtents[i];
			}
			return sum;
		}
		template<typename T,size_t... index>
		static void setupHelper(std::index_sequence<index...>, EvalState& state, nix::Env& env, const T& target, span<Value*,extent> out){
			( Modifiers::setup(state, env, target, out.template subspan<cumulative(index),Modifiers::extent>()), ... );
		}
		template<typename T,size_t... index>
		void initHelper(std::index_sequence<index...>,EvalState& state, T& target, span<Value* const,extent> data){
			( std::get<index>(*this).init(state, target, data.template subspan<cumulative(index),Modifiers::extent>()), ... );
		}
		template<typename T,size_t... index>
		void sanitiseHelper(std::index_sequence<index...>,EvalState& state, const T& target, nix::DebugTrace& trace) const {
			( std::get<index>(*this).sanitise(state, target, trace), ...);
		}
	public:
		template<typename T>
		static void setup(EvalState& state, nix::Env& env, const T& target, span<Value*,extent> out){
			return setupHelper(std::index_sequence_for<Modifiers...>{}, state, env, target, out);
		}
		template<typename T>
		void init(EvalState& state, T& copy, span<Value* const,extent> data){
			initHelper(std::index_sequence_for<Modifiers...>{}, state, copy, data);
		}
		template<typename T>
		void sanitise(EvalState& state, const T& target, nix::DebugTrace& trace) const {
			sanitiseHelper(std::index_sequence_for<Modifiers...>{}, state, target, trace);
		}
	};

	template<typename Modifier>
	struct CastPointer : private Modifier{
		using Modifier::extent;
	private:
		using SubType = std::remove_const_t<std::remove_pointer_t<typename Modifier::TargetType>>;
	public:
		template<typename T>
		static void setup(EvalState& state, nix::Env& env, const T& target, span<Value*,extent> out){
			Modifier::setup(state, env, static_cast<const SubType*>(target), out);
		}
		template<typename T>
		void init(EvalState& state, T& copy, span<Value* const,extent> data){
			const SubType* ptr = static_cast<SubType*>(copy);
			Modifier::init(state, ptr, data);
			copy = const_cast<SubType*>(ptr);
		}
		template<typename T>
		void sanitise(EvalState& state, const T& target, nix::DebugTrace& trace) const {
			Modifier::sanitise(state,static_cast<const SubType*>(target), trace);
		}
	};

	template<typename T,typename Modifier>
	struct CopyExpr : private Modifier{
		using Modifier::extent;
		std::optional<T> carrier;
		using TargetType = const T*;
		static void setup(EvalState& state, nix::Env& env, const T* target, span<Value*, extent> out){
			Modifier::setup(state, env, *target, out);
		}
		void init(EvalState& state, const T*& copy, span<Value* const,extent> data){
			carrier.emplace(*copy);
			copy = &*carrier;
			Modifier::init(state, *carrier, data);
		}
		T& getCopy(){
			return *carrier;
		}
		void sanitise(EvalState& state, const T* target, nix::DebugTrace& trace) const {
			if(&trace.expr == (T*)this){
				nix::DebugTrace copy = nix::DebugTrace(std::move(trace));
				new (&trace) nix::DebugTrace{
					.pos = std::move(copy.pos),
					.expr = *target,
					.env = copy.env,
					.hint = copy.hint,
					.isError = copy.isError
				};
			}
			Modifier::sanitise(state, *target, trace);
		}
	};

	struct ThunkExpr{
		static constexpr size_t extent = 1;
		ExprValue vexpr;
		using TargetType = nix::Expr*;
		static void setup(EvalState& state, nix::Env& env, nix::Expr* target, span<Value*,1> out){
			if(target == nullptr){
				out[0] = nullptr;
			}else{
				out[0] = target->maybeThunk(state, env);
			}
		}
		void init(EvalState& state, nix::Expr*& copy, span<Value* const,1> data){
			vexpr.internal = copy;
			vexpr.value = data[0];
			if(copy != nullptr){
				copy = &vexpr;
			}
		}
		void sanitise(EvalState& state, const nix::Expr* target, nix::DebugTrace& trace) const {}
	};

	template<auto handle,typename Inner = ThunkExpr>
	struct Member : private Inner{
		using Inner::extent;
		using TargetType = std::remove_cvref_t<std::tuple_element_t<0, boost::callable_traits::args_t<decltype(handle)>>>;
		template<typename T,size_t extent>
		static void setup(EvalState& state, nix::Env& env, const T& target, span<Value*,extent> out){
			Inner::setup(state, env, std::invoke(handle,target), out);
		}
		template<typename T,size_t extent>
		void init(EvalState& state, T& copy, span<Value* const,extent> data){
			Inner::init(state, std::invoke(handle, copy), data);
		}
		template<typename T>
		void sanitise(EvalState& state, const T& target, nix::DebugTrace& trace) const {
			Inner::sanitise(state, std::invoke(handle, target), trace);
		}
	};

	template<auto filter, typename Inner>
	struct Filter : private Inner{
		using Inner::extent;
		using TargetType = Inner::TargetType;
		template<typename T>
		static void setup(EvalState& state, nix::Env& env, const T& target, span<Value*,extent> out){
			if(filter(target)){
				Inner::setup(state, env, target, out);
			}
		}
		template<typename T>
		void init(EvalState& state, T& copy, span<Value* const,extent> data){
			if(filter(copy)){
				Inner::init(state, copy, data);
			}
		}
		template<typename T>
		void sanitise(EvalState& state, const T& target, nix::DebugTrace& trace) const {
			if(filter(target)){
				Inner::sanitise(state, target, trace);
			}
		}
	};

	template<typename Inner>
	struct Span{
		static constexpr size_t extent = 1;
		static constexpr size_t depth = Inner::extent;
	private:
		using InnerTarget = Inner::TargetType;
	public:
		using TargetType = span<InnerTarget>;
		std::unique_ptr<Inner[]> innerMemory;
		std::unique_ptr<InnerTarget[]> replacementStorage;
		static void setup(EvalState& state, nix::Env& env, TargetType target, span<Value*,1> out){
			nix::ListBuilder lb = state.buildList(target.size() * depth);
			span<Value*> lspan = span<Value*>(lb.elems,target.size() * depth);
			for(size_t i = 0;i < target.size();i++){
				Inner::setup(state, env, target[i], lspan.subspan(i * depth).first<depth>());
			}
			bool seenNonNull = false;
			for(size_t i = 0;i < target.size() * depth;i++){
				if(lb.elems[i] == nullptr){
					lb.elems[i] = &Value::vNull;
				}else{
					seenNonNull = true;
				}
			}
			if(seenNonNull){
				[[unlikely]];
				out[0] = state.allocValue();
				out[0]->mkList(lb);
			}
		}
	public:
		void init(EvalState& state, TargetType& copy, span<Value* const,1> dataspan){
			Value* data = dataspan[0];
			state.forceValue(*data, nix::noPos);
			if(data->type() != nix::nNull){
				[[unlikely]];
				state.forceList(*data, nix::noPos, "inside greedy modifier evaluator");
				nix::ListView list = data->listView();
				span<Value* const> lspan = list.span();
				size_t itemCount = list.size() / Inner::extent;
				innerMemory.reset(new Inner[itemCount]);
				replacementStorage.reset(std::allocator<InnerTarget>{}.allocate(list.size()));
				for(size_t i = 0;i < itemCount;i++){
					new (replacementStorage.get() + i) InnerTarget(copy[i]);
					innerMemory[i].init(state, replacementStorage[i], lspan.subspan(i * depth).first<depth>());
				}
				copy = {replacementStorage.get(), itemCount};
			}
		}
		template<typename T>
		void sanitise(EvalState& state, T target, nix::DebugTrace& trace) const {
			if(innerMemory.get() == nullptr){
				return;
			}
			TargetType span = target;
			for(uint32_t index = 0;index < span.size();index++){
				innerMemory[index].sanitise(state, span[index], trace);
			}
		}
	};


	template<auto ptrHandle,auto extentHandle,typename Inner>
	struct ProxiedSpan : private Span<Inner>{
		using Span<Inner>::extent;
		using InnerTarget = Span<Inner>::TargetType;
		using TargetType = std::remove_cvref_t<std::tuple_element_t<0, boost::callable_traits::args_t<decltype(ptrHandle)>>>;
		template<typename T>
		static void setup(EvalState& state, nix::Env& env, const T& target, span<Value*,1> out){
			Span<Inner>::setup(state, env, InnerTarget{std::invoke(ptrHandle,target),std::invoke(extentHandle,target)}, out);
		}
		template<typename T>
		void init(EvalState& state, T& copy, span<Value* const,1> data){
			auto& ptr = std::invoke(ptrHandle, copy);
			auto& ext = std::invoke(extentHandle, copy);
			InnerTarget span = {ptr, ext};
			Span<Inner>::init(state, span, data);
			ptr = span.data();
			ext = span.size();
		}
		template<typename T>
		void sanitise(EvalState& state, const T& target, nix::DebugTrace& trace) const {
			return Span<Inner>::sanitise(state, InnerTarget{std::invoke(ptrHandle,target),std::invoke(extentHandle,target)}, trace);
		}
	};
}

// In nix, primitive operator calls mess with blackhole detection which can result in stack overflows. So instead of replacing nix expressions with primitive operator calls we use a custom nix expression.

template<typename ExprType,typename Modifier>
struct DeepThunk : nix::Expr{
	const ExprType* internal;
	DeepThunk(const ExprType* in): internal(in){}
	virtual void show(const SymbolTable & symbols, std::ostream & str) const override{ internal->show(symbols,str); }
	virtual nix::PosIdx getPos() const override{ return internal->getPos(); }
	virtual void eval(EvalState& state, Env& env, Value& v) override{
		mod::CopyExpr<ExprType, Modifier> mod;
		mod.init(state, internal, span<Value* const,Modifier::extent>(env.values,Modifier::extent));
		try{
			mod.getCopy().eval(state, *env.up, v);
		}catch(nix::EvalBaseError& e){
			std::list<nix::DebugTrace>& debugTraces = e.state.debugTraces;
			for(nix::DebugTrace& dt : e.state.debugTraces){
				mod.sanitise(state, internal, dt);
			}
			throw;
		}
	}
	virtual Value* maybeThunk(EvalState& state, Env& env) override{
		Value* v = state.allocValue();
		v->mkThunk(&env, this);
		return v;
	}
};

template<typename ExprType,typename Modifier>
Value* mkModifiers(EvalState& state, Env& env, const ExprType* val){
	using DName = DeepThunk<ExprType, Modifier>;
	using TName = mod::CopyExpr<ExprType,Modifier>;

	nix::Env& newEnv = state.mem.allocEnv(Modifier::extent);
	newEnv.up = &env;
	TName::setup(state, env, val, span<Value*,Modifier::extent>(newEnv.values,Modifier::extent));
	for(size_t i = 0;i < Modifier::extent;i++){
		if(newEnv.values[i] == nullptr){
			newEnv.values[i] = &Value::vNull;
		}
	}

	DName* t = new (gc_allocator<DName>().allocate(1)) DName(val);
	return t->maybeThunk(state, newEnv);
};

}

#define MK_RAW_GREEDY(name) \
template<> \
struct Greedy<nix::name> : nix::name{ \
	Greedy(nix::name&& t); \
	virtual Value* maybeThunk(EvalState& state, Env& env) override; \
}; \
Greedy<nix::name>::Greedy(nix::name&& t): nix::name(std::move(t)){}
#define MK_GREEDY(name, ...) \
MK_RAW_GREEDY(name) \
Value* Greedy<nix::name>::maybeThunk(EvalState& state, Env& env) { \
	return mkModifiers<nix::name, __VA_ARGS__>(state, env, this); \
}
#define MK_EVAL_GREEDY(name) \
MK_RAW_GREEDY(name) \
Value* Greedy<nix::name>::maybeThunk(EvalState& state, Env& env) { \
	Value* v = state.allocValue(); \
	nix::name::eval(state, env, *v); \
	return v; \
}

#include "greedy.h"

namespace gpin{

Value* Greedy<ExprCall>::maybeThunk(EvalState& state, Env& env){
	Value* fThunk = fun->maybeThunk(state, env);
	for (size_t i = 0; i < args->size(); ++i){
		Value* n = state.allocValue();
		n->mkApp(fThunk, (*args)[i]->maybeThunk(state, env));
		fThunk = n;
	}
	return fThunk;
};

Value* Greedy<nix::ExprAssert>::maybeThunk(EvalState& state, Env& env){
	using namespace mod;
	if(dynamic_cast<nix::ExprOpEq*>(cond)){
		using TMod = Tuple<
			Member<&nix::ExprAssert::cond,CastPointer<CopyExpr<nix::ExprOpEq, Tuple<Member<&nix::ExprOpEq::e1>,Member<&nix::ExprOpEq::e2>>>>>,
			Member<&nix::ExprAssert::body>
		>;
		return mkModifiers<nix::ExprAssert, TMod>(state, env, this);
	}else{
		using TMod = Tuple<
			Member<&nix::ExprAssert::cond>,
			Member<&nix::ExprAssert::body>
		>;
		return mkModifiers<nix::ExprAssert, TMod>(state, env, this);
	}
}

template<typename E>
Value* maybeThunkOnBody(EvalState& state, Env& env, E& expr){
	ExprThunkify thunkMaker(expr.body);
	E copy(expr);
	copy.body = &thunkMaker;
	Value dummy;
	copy.eval(state, env, dummy);
	if(dummy.isThunk()){
		const Value::ClosureThunk& thunk = dummy.thunk();
		return thunk.expr->maybeThunk(state, *thunk.env);
	}else{
		nix::panic("a thunk was expected");
	}
}

Value* Greedy<ExprLet>::maybeThunk(EvalState& state, Env& env){
	return maybeThunkOnBody<ExprLet>(state, env, *this);
}
Value* Greedy<ExprWith>::maybeThunk(EvalState& state, Env& env){
	return maybeThunkOnBody<ExprWith>(state, env, *this);
}

}